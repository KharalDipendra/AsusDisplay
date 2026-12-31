// The local server. The command-line tool sends its work here while the app runs, and a second
// start of the app asks to be shown.
//
// One thread, one caller at a time. A caller sends one line:
//   AUTH token PING                 answered with OK
//   AUTH token SHOW [m=1] [p=page]  brings the window to the front, answered with OK
//   AUTH token CLI {"cmd": ...}     passed to the worker, answered with one line of JSON
// Anything else gets no answer.
#include "base/buf.h"
#include "base/clock.h"
#include "base/json.h"
#include "base/number.h"
#include "base/str_list.h"
#include "base/text.h"
#include "base/thread.h"
#include "remote/connection.h"
#include "worker.h"
#include <string.h>

enum { LINE_LIMIT_MS = 500, REPLY_LIMIT_MS = 8000, LONG_REPLY_LIMIT_MS = 20000 };
// The server may be busy with a command of the tool. Giving up on it early would start a second app
// on the same monitors.
enum { SECOND_START_LIMIT_MS = LONG_REPLY_LIMIT_MS + 1000 };

// ---- work for the worker

// Both threads know the call. Whoever is done with it last releases it.
struct DaemonCall {
    Arena arena;
    CliRequest request;
    const Json *reply;
    bool answered, abandoned;
};

static struct {
    Mutex lock;
    Cond changed; // a call was answered, or the server has to end
    bool stopping, running;
    Thread thread;
    Socket listener;
    u16 port;
    char token[33];
} server = {.lock = MUTEX_INIT, .changed = COND_INIT};

const CliRequest *daemon_call_request(const DaemonCall *c) {
    return &c->request;
}
Arena *daemon_call_arena(DaemonCall *c) {
    return &c->arena;
}

static void release_call(DaemonCall *c) {
    Arena arena = c->arena; // the call itself lives in it
    arena_release(&arena);
}

void daemon_call_answer(DaemonCall *c, const Json *reply) {
    mutex_lock(&server.lock);
    bool abandoned = c->abandoned;
    c->reply = reply;
    c->answered = true;
    cond_signal(&server.changed);
    mutex_unlock(&server.lock);
    if (abandoned) release_call(c);
}

static DaemonCall *new_call(void) {
    Arena arena = {0};
    DaemonCall *c = NEW(&arena, DaemonCall);
    c->arena = arena;
    return c;
}

static bool wait_for_answer(DaemonCall *c, u32 limit_ms) {
    u64 now = now_ms(), deadline = now + limit_ms;
    mutex_lock(&server.lock);
    for (; !c->answered && !server.stopping && now < deadline; now = now_ms()) {
        cond_wait(&server.changed, &server.lock, (u32)(deadline - now));
    }
    bool answered = c->answered;
    c->abandoned = !answered;
    mutex_unlock(&server.lock);
    return answered;
}

static void send_reply(Socket s, const Json *reply) {
    Arena t = {0};
    char *line = str_fmt(&t, "%s\n", json_text(&t, reply, false));
    socket_write(s, line, strlen(line));
    arena_release(&t);
}
static void send_error(Socket s, const char *text) {
    Arena t = {0};
    send_reply(s, cli_error(&t, text));
    arena_release(&t);
}

static bool takes_long(const CliRequest *r) {
    return r->kind == CLI_STATUS || r->kind == CLI_APPLY_PROFILE;
}

static void answer_cli(Socket s, const char *text) {
    DaemonCall *c = new_call();
    Err err;
    Json *json = json_parse(&c->arena, text, &err);
    if (!json || !cli_request_parse(json, &c->request, &err)) {
        fail_context(&err, "invalid CLI request");
        send_error(s, err.msg);
        release_call(c);
        return;
    }
    u32 limit = takes_long(&c->request) ? LONG_REPLY_LIMIT_MS : REPLY_LIMIT_MS;
    commands_push((Command){.kind = CMD_CLI, .call = c});
    if (!wait_for_answer(c, limit)) {
        send_error(s, "daemon timed out");
        return;
    }
    if (c->reply)
        send_reply(s, c->reply);
    else
        send_error(s, "daemon timed out");
    release_call(c);
}

// ---- a second start of the app

static bool parse_index(const char *text, int *out) {
    i64 number;
    if (!is_digit((u8)*text) || !parse_number(text, &number) || number > INT32_MAX) return false;
    *out = (int)number;
    return true;
}

// "SHOW", "SHOW 2" or "SHOW m=2 p=profiles".
static bool parse_show(Arena *a, const char *command, int *monitor, const char **page) {
    bool any = false;
    *monitor = -1;
    *page = NULL;
    if (str_eq(command, "SHOW")) return true;
    if (!str_starts(command, "SHOW ")) return false;
    char *rest = str_trim(a, command + strlen("SHOW "));
    if (parse_index(rest, monitor)) return true;
    for (char *c = rest; *c; c++)
        if (is_space((u8)*c)) *c = ' ';
    StrList words = str_split(a, rest, ' ');
    for (size_t i = 0; i < words.len; i++) {
        const char *word = words.at[i];
        if (!*word) continue;
        if (str_starts(word, "p="))
            *page = word + 2;
        else if (!str_starts(word, "m=") || !parse_index(word + 2, monitor))
            return false;
        any = true;
    }
    return any;
}

static void answer_show(Socket s, const char *command) {
    WorkerEvent e = {.kind = WE_SHOW};
    if (!parse_show(&e.arena, command, &e.number, &e.text)) {
        arena_release(&e.arena);
        return;
    }
    socket_write(s, "OK\n", 3);
    events_push(e);
}

bool daemon_activate_existing(int monitor, const char *page, bool show) {
    Arena t = {0};
    Buf line = {.arena = &t};
    char *name = page ? str_trim(&t, page) : NULL;
    buf_puts(&line, show ? "SHOW" : "PING");
    if (show && monitor >= 0) buf_fmt(&line, " m=%d", monitor);
    if (show && !str_empty(name)) buf_fmt(&line, " p=%s", name);
    char *reply = ipc_send_line(&t, buf_str(&line), SECOND_START_LIMIT_MS);
    bool is_running = reply && str_starts(reply, "OK");
    arena_release(&t);
    return is_running;
}

// ---- the thread

static void serve(Socket s) {
    Arena t = {0};
    char *line = socket_read_line(&t, s, LINE_LIMIT_MS);
    const char *command = line ? auth_strip(line, server.token) : NULL;
    if (!command) {
        // No answer: neither for a stranger nor for a silent caller.
    } else if (str_starts(command, "CLI ")) {
        answer_cli(s, command + strlen("CLI "));
    } else if (str_eq(command, "PING")) {
        socket_write(s, "OK\n", 3);
    } else {
        answer_show(s, command);
    }
    arena_release(&t);
}

static bool is_stopping(void) {
    mutex_lock(&server.lock);
    bool stopping = server.stopping;
    mutex_unlock(&server.lock);
    return stopping;
}

static void server_loop(void *unused) {
    (void)unused;
    while (!is_stopping()) {
        Socket s = ipc_accept(server.listener);
        if (s == NO_SOCKET) return;
        if (!is_stopping()) serve(s);
        socket_close(s);
    }
}

void daemon_start(void) {
    if (server.running || !token_make(server.token)) return;
    server.listener = ipc_listen(&server.port);
    if (server.listener == NO_SOCKET) return;
    server.stopping = false;
    server.running = endpoint_write(server.port, server.token, NULL)
                     && thread_start(&server.thread, server_loop, NULL);
    if (!server.running) socket_close(server.listener);
}

// The thread waits for a caller, so the way to wake it is to be one.
static void call_own_server(void) {
    Endpoint own = {.port = server.port, .ipv4 = 0x7F000001};
    Socket s = ipc_connect(&own, 1000);
    if (s != NO_SOCKET) socket_close(s);
}

void daemon_stop(void) {
    if (!server.running) return;
    mutex_lock(&server.lock);
    server.stopping = true;
    cond_signal(&server.changed);
    mutex_unlock(&server.lock);
    call_own_server();
    thread_join(server.thread);
    socket_close(server.listener);
    endpoint_remove();
    server.running = false;
}
