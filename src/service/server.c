// See server.h.
#include "server.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/number.h"
#include "base/str_list.h"
#include "base/text.h"
#include "base/thread.h"
#include "remote/connection.h"
#include <string.h>

// ---- questions of the tool

// Known to two threads. The last one that is done with it releases it.
struct Call {
    // The call itself lives in it too.
    Arena arena;
    Query query;
    // One line of JSON, or NULL.
    const char *answer;
    bool is_answered;
    // Nobody waits for the answer any more.
    bool is_abandoned;
};

// One for the program, like the file that tells others where to reach it.
static struct {
    Mutex lock;
    // A call was answered, or the thread has to end.
    Cond changed;
    bool is_running, is_stopping;
    Thread thread;
    Socket listener;
    u16 port;
    char token[TOKEN_TEXT];
} server = {.lock = MUTEX_INIT, .changed = COND_INIT};

static void release_call(Call *call) {
    Arena arena = call->arena;
    arena_release(&arena);
}

const Query *call_query(const Call *call) {
    return &call->query;
}

bool call_is_abandoned(const Call *call) {
    mutex_lock(&server.lock);
    bool is_abandoned = call->is_abandoned;
    mutex_unlock(&server.lock);
    return is_abandoned;
}

void call_answer(Call *call, const Json *answer) {
    if (answer) call->answer = json_text(&call->arena, answer, false);
    mutex_lock(&server.lock);
    bool is_abandoned = call->is_abandoned;
    call->is_answered = true;
    cond_signal(&server.changed);
    mutex_unlock(&server.lock);
    if (is_abandoned) release_call(call);
}

// False when there is none in time. The call then belongs to whoever answers it.
static bool wait_for_answer(Call *call, u32 limit_ms) {
    u64 now = now_ms(), deadline = now + limit_ms;
    mutex_lock(&server.lock);
    while (!call->is_answered && !server.is_stopping && now < deadline) {
        cond_wait(&server.changed, &server.lock, (u32)(deadline - now));
        now = now_ms();
    }
    bool is_answered = call->is_answered;
    call->is_abandoned = !is_answered;
    mutex_unlock(&server.lock);
    return is_answered;
}

static void send_line(Socket s, const char *text) {
    Arena t = {0};
    const char *line = str_fmt(&t, "%s\n", text);
    socket_write(s, line, strlen(line));
    arena_release(&t);
}
static void send_error(Socket s, const char *message) {
    Arena t = {0};
    send_line(s, json_text(&t, answer_error_json(&t, message), false));
    arena_release(&t);
}

// NULL, with the reason, when it is no question of the tool.
static Call *new_call(const char *text, Err *err) {
    Arena arena = {0};
    Call *call = NEW(&arena, Call);
    Json *json = json_parse(&arena, text, err);
    if (!json || !query_from_json(json, &call->query, err)) {
        arena_release(&arena);
        fail_context(err, "invalid CLI request");
        return NULL;
    }
    call->arena = arena;
    return call;
}

static void answer_question(Socket s, const char *text) {
    static const char NO_ANSWER[] = "daemon timed out";
    Err err;
    Call *call = new_call(text, &err);
    if (!call) {
        send_error(s, err.msg);
        return;
    }
    // The caller may have given up while others were served.
    if (socket_was_left(s)) {
        release_call(call);
        return;
    }
    u32 limit_ms = query_time_limit_ms(call->query.kind);
    bool was_sent = request_send((Request){.kind = REQUEST_CALL, .call = call});
    if (was_sent && !wait_for_answer(call, limit_ms)) {
        send_error(s, NO_ANSWER);
        return;
    }
    if (call->answer)
        send_line(s, call->answer);
    else
        send_error(s, NO_ANSWER);
    release_call(call);
}

// ---- a second start of the app

static bool parse_index(const char *text, int *out) {
    i64 number;
    if (!is_digit((u8)*text) || !parse_number(text, &number) || number > INT32_MAX) return false;
    *out = (int)number;
    return true;
}

bool show_command_parse(Arena *a, const char *command, MonitorHandle *monitor, const char **page) {
    *monitor = NO_MONITOR;
    *page = NULL;
    if (str_eq(command, "SHOW")) return true;
    if (!str_starts(command, "SHOW ")) return false;
    char *rest = str_trim(a, command + strlen("SHOW "));
    if (parse_index(rest, monitor)) return true;
    for (char *c = rest; *c; c++)
        if (is_space((u8)*c)) *c = ' ';
    StrList words = str_split(a, rest, ' ');
    bool any = false;
    for (size_t i = 0; i < words.len; i++) {
        const char *word = words.at[i];
        if (!*word) continue;
        if (str_starts(word, "p="))
            *page = word + strlen("p=");
        else if (!str_starts(word, "m=") || !parse_index(word + strlen("m="), monitor))
            return false;
        any = true;
    }
    return any;
}

static void answer_show(Socket s, const char *command) {
    Event e = {.kind = EVENT_SHOW};
    if (!show_command_parse(&e.arena, command, &e.show.monitor, &e.show.page)) {
        arena_release(&e.arena);
        return;
    }
    send_line(s, "OK");
    event_send(e);
}

bool server_show_running(int monitor, const char *page, bool show) {
    // The running app may be busy with a question of the tool. Giving up on it early would start a
    // second one on the same monitors.
    u32 limit_ms = query_time_limit_ms(QUERY_STATUS) + IPC_MARGIN_MS;
    Arena t = {0};
    Buf line = {.arena = &t};
    const char *name = page ? str_trim(&t, page) : NULL;
    buf_puts(&line, show ? "SHOW" : "PING");
    if (show && monitor >= 0) buf_fmt(&line, " m=%d", monitor);
    if (show && !str_empty(name)) buf_fmt(&line, " p=%s", name);
    const char *answer = ipc_send_line(&t, buf_str(&line), limit_ms);
    bool is_running = answer && str_starts(answer, "OK");
    arena_release(&t);
    return is_running;
}

// ---- the thread

static void serve(Socket s) {
    enum { LINE_LIMIT_MS = 500 };
    Arena t = {0};
    const char *line = socket_read_line(&t, s, IPC_MAX_QUESTION, LINE_LIMIT_MS);
    const char *command = line ? auth_strip(line, server.token) : NULL;
    if (!command) {
        // Neither strangers nor those who say nothing get an answer.
    } else if (str_starts(command, "CLI ")) {
        answer_question(s, command + strlen("CLI "));
    } else if (str_eq(command, "PING")) {
        send_line(s, "OK");
    } else {
        answer_show(s, command);
    }
    arena_release(&t);
}

static bool is_stopping(void) {
    mutex_lock(&server.lock);
    bool stopping = server.is_stopping;
    mutex_unlock(&server.lock);
    return stopping;
}

static void serve_callers(void *unused) {
    (void)unused;
    while (!is_stopping()) {
        Socket s = ipc_accept(server.listener);
        if (s == NO_SOCKET) return;
        if (!is_stopping()) serve(s);
        socket_close(s);
    }
}

void server_start(void) {
    if (server.is_running || !token_make(server.token)) return;
    server.listener = ipc_listen(&server.port);
    if (server.listener == NO_SOCKET) return;
    server.is_stopping = false;
    server.is_running = endpoint_write(server.port, server.token, NULL)
                        && thread_start(&server.thread, serve_callers, NULL);
    if (!server.is_running) socket_close(server.listener);
}

// The thread waits for a caller, so the way to wake it is to be one.
static void call_own_server(void) {
    Endpoint own = {.port = server.port, .ipv4 = 0x7F000001};
    Socket s = ipc_connect(&own, 1000);
    if (s != NO_SOCKET) socket_close(s);
}

void server_stop(void) {
    if (!server.is_running) return;
    mutex_lock(&server.lock);
    server.is_stopping = true;
    cond_signal(&server.changed);
    mutex_unlock(&server.lock);
    call_own_server();
    thread_join(server.thread);
    socket_close(server.listener);
    endpoint_remove();
    server.is_running = false;
}
