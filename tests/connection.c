// The connection between the command-line tool and the app: where the app listens, the token, and
// how long the tool waits for an app that misbehaves.
#include "check.h"
#include "base/clock.h"
#include "base/config.h"
#include "base/thread.h"
#include "cli/commands.h"
#include "remote/connection.h"
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

static Arena g_arena;
// For a loop over cases: says which one.
#define CHECK_CASE(ok, name) check(__FILE__, __LINE__, ok, name)

// ---- daemon.addr and the token

static void test_endpoint(void) {
    static const struct {
        const char *text;
        u16 port;
        const char *token;
    } good[] = {
        {"127.0.0.1:43210 deadbeef\n", 43210, "deadbeef"},
        {"[::1]:42000 tok", 42000, "tok"},
        {" 127.0.0.1:0080", 80, ""},
        {"127.0.0.1:1\ttok more", 1, "tok"},
    };
    static const char *const bad[] = {"",
                                      "127.0.0.1",
                                      "127.0.0.1:",
                                      "127.0.0.1:65536",
                                      "127.0.0.1:+1",
                                      "127.0.0.1:80x",
                                      "0.0.0.0:42000 tok",
                                      "192.168.1.10:42000 tok",
                                      "10.0.0.1:42000",
                                      "8.8.8.8:80",
                                      "[::]:42000",
                                      "::1:80",
                                      "[::1]80",
                                      "]:80",
                                      ":80",
                                      "localhost:80"};
    Endpoint e;
    for (size_t i = 0; i < COUNT(good); i++) {
        CHECK_CASE(endpoint_parse(good[i].text, &e) && e.port == good[i].port, good[i].text);
        CHECK_TEXT(e.token, good[i].token);
    }
    for (size_t i = 0; i < COUNT(bad); i++)
        CHECK_CASE(!endpoint_parse(bad[i], &e), bad[i]);

    Err err = {0};
    CHECK(!endpoint_write(1234, "", NULL));
    CHECK(endpoint_write(1234, "secret", &err));
    CHECK_TEXT(read_text(&g_arena, config_path(&g_arena, "daemon.addr")),
               "127.0.0.1:1234 secret\n");
#ifndef _WIN32
    struct stat st;
    CHECK(stat(config_path(&g_arena, "daemon.addr"), &st) == 0 && (st.st_mode & 0777) == 0600);
#endif
    CHECK(endpoint_read(&e) && e.port == 1234 && str_eq(e.token, "secret"));
    endpoint_remove();
    CHECK(!endpoint_read(&e));
}

static void test_token(void) {
    char one[TOKEN_TEXT], two[TOKEN_TEXT];
    CHECK(token_make(one) && token_make(two));
    CHECK_CASE(strlen(one) == 32 && strspn(one, "0123456789abcdef") == 32, one);
    CHECK(!str_eq(one, two));

    static const struct {
        const char *line, *token, *command;
    } cases[] = {
        {"AUTH abc123 CLI {}", "abc123", "CLI {}"},
        {"  AUTH s   PING", "s", "PING"},
        {"AUTH abc124 CLI {}", "abc123", NULL},
        {"CLI {}", "abc123", NULL},
        {"CLI {}", NULL, "CLI {}"},
        {"AUTH s", "s", NULL},
        {"AUTH ss PING", "s", NULL},
        {"AUTH  PING", "s", NULL},
        {"auth s PING", "s", NULL},
        {"", "s", NULL},
    };
    for (size_t i = 0; i < COUNT(cases); i++)
        CHECK_TEXT(auth_strip(cases[i].line, cases[i].token), cases[i].command);
}

// ---- the connection

typedef enum {
    ANSWER,
    LONG_ANSWER,
    SILENT,
    SLOW,
    HANG_UP,
    TOO_LONG,
    NOT_JSON,
    NO_LINE_END
} Behaviour;
typedef struct {
    Socket listener;
    char token[TOKEN_TEXT];
    Behaviour behaviour;
    char *received;
    Arena arena;
} Server;

static void serve_one(void *arg) {
    Server *server = arg;
    Socket s = ipc_accept(server->listener);
    if (s == NO_SOCKET) return;
    char *line = socket_read_line(&server->arena, s, IPC_MAX_QUESTION, 1000);
    server->received = line ? str_dup(&server->arena, auth_strip(line, server->token)) : NULL;
    static char filler[IPC_MAX_ANSWER];
    memset(filler, 'x', sizeof filler);
    switch (server->behaviour) {
    case ANSWER: socket_write(s, "{\"ok\":true,\"items\":[]}\n", 23); break;
    case LONG_ANSWER:
        // JSON may have as much space in it as it likes.
        memset(filler, ' ', sizeof filler);
        socket_write(s, "{", 1);
        socket_write(s, filler, sizeof filler / 2);
        socket_write(s, "\"ok\":true}\n", 11);
        break;
    case SILENT: sleep_ms(600); break;
    case SLOW:
        for (int i = 0; i < 12 && socket_write(s, "{", 1); i++)
            sleep_ms(50);
        break;
    case HANG_UP: break;
    case TOO_LONG:
        if (socket_write(s, filler, sizeof filler)) socket_write(s, "x\n", 2);
        break;
    case NOT_JSON: socket_write(s, "nonsense\n", 9); break;
    case NO_LINE_END: socket_write(s, "{\"ok\":false}", 12); break;
    }
    socket_close(s);
}

static void test_connection(void) {
    static const struct {
        Behaviour behaviour;
        const char *reply;
    } cases[] = {
        {ANSWER, "{\"ok\":true,\"items\":[]}"},
        {LONG_ANSWER, "{\"ok\":true}"},
        {SILENT, NULL},
        {SLOW, NULL},
        {HANG_UP, NULL},
        {TOO_LONG, NULL},
        {NOT_JSON, NULL},
        {NO_LINE_END, "{\"ok\":false}"},
    };
    Server server = {0};
    u16 port = 0;
    Json *request = json_parse(
        &g_arena, "{\"cmd\":\"get\",\"display\":null,\"feature\":\"brightness é\"}", NULL);
    server.listener = ipc_listen(&port);
    CHECK(server.listener != NO_SOCKET && token_make(server.token)
          && endpoint_write(port, server.token, NULL));
    if (server.listener == NO_SOCKET) return;
    for (size_t i = 0; i < COUNT(cases); i++) {
        Thread t;
        server.behaviour = cases[i].behaviour;
        if (!thread_start(&t, serve_one, &server)) {
            CHECK(false);
            break;
        }
        u64 start = now_ms();
        Json *reply;
        IpcResult result = ipc_request(&g_arena, request, 300, &reply);
        u64 took = now_ms() - start;
        thread_join(t);
        char *name = str_fmt(&g_arena, "server behaviour %zu", i);
        CHECK_TEXT(reply ? json_text(&g_arena, reply, false) : NULL, cases[i].reply);
        CHECK_CASE(result == (reply ? IPC_ANSWERED : IPC_NO_ANSWER), name);
        CHECK_CASE(took < 550, name);
        CHECK_TEXT(server.received,
                   "CLI {\"cmd\":\"get\",\"display\":null,\"feature\":\"brightness é\"}");
    }
    socket_close(server.listener);
    Json *reply;
    CHECK(ipc_request(&g_arena, request, 300, &reply) == IPC_NOT_RUNNING && !reply);
    endpoint_remove();
    CHECK(!ipc_send_line(&g_arena, "PING", 300));
    arena_release(&server.arena);
}

// ---- the tool

// How often the tool went to the monitors itself.
static int g_visits;
Monitor *open_monitors(Arena *a, const Command *c, size_t *count, Err *err) {
    (void)a;
    (void)c;
    g_visits++;
    *count = 0;
    fail(err, "no monitors");
    return NULL;
}
bool on_monitors(Arena *a, const Command *c, OnMonitor *act, Err *err) {
    (void)act;
    size_t count;
    return open_monitors(a, c, &count, err);
}

// Two programs at the monitors at once disturb each other, so the tool goes there only when no app
// is running.
static void test_who_asks_the_monitors(void) {
    static const struct {
        Behaviour behaviour;
        bool ok;
        const char *error;
    } CASES[] = {
        {ANSWER, true, ""},
        {HANG_UP, false, "the running app gave no answer"},
        {NOT_JSON, false, "the running app gave no answer"},
        {NO_LINE_END, false, "daemon request failed"},
    };
    const Command get = {
        .id = CMD_GET, .ddc = DDC_DEFAULTS, .query = {.kind = QUERY_GET, .get = {"brightness"}}};
    Server server = {0};
    u16 port = 0;
    Err err;
    server.listener = ipc_listen(&port);
    CHECK(server.listener != NO_SOCKET && token_make(server.token)
          && endpoint_write(port, server.token, NULL));
    for (size_t i = 0; i < COUNT(CASES); i++) {
        Thread t;
        server.behaviour = CASES[i].behaviour;
        err.msg[0] = 0;
        CHECK(thread_start(&t, serve_one, &server));
        CHECK(ask(&g_arena, &get, &err) == CASES[i].ok);
        thread_join(t);
        CHECK_TEXT(err.msg, CASES[i].error);
        CHECK(g_visits == 0);
    }
    socket_close(server.listener);
    CHECK(!ask(&g_arena, &get, &err) && g_visits == 1);
    CHECK_TEXT(err.msg, "no monitors");
    arena_release(&server.arena);
}

int main(void) {
    const char *home = use_private_home(&g_arena);
    test_endpoint();
    test_token();
    test_connection();
    test_who_asks_the_monitors();
    remove_folder(&g_arena, home);
    arena_release(&g_arena);
    return failures != 0;
}
