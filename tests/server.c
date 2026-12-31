// The local server with real sockets, and the answers to the command-line tool.
#include "desk_stand_in.h"
#include "remote/connection.h"
#include "service/calls.h"
#include "service/server.h"
#include <string.h>

static Arena arena;

// ---- the service, on the thread of the server

static struct {
    // Takes no more requests.
    bool has_ended;
    // Keeps the call instead of answering it.
    bool is_busy;
    Call *_Atomic waiting;
} service;

u32 request_send(Request r) {
    if (service.has_ended) return 0;
    CHECK(r.kind == REQUEST_CALL);
    if (service.is_busy)
        service.waiting = r.call;
    else
        calls_answer(&desk, r.call);
    return 1;
}

static void begin(void) {
    service.has_ended = service.is_busy = false;
    open_desk();
    add_monitor("a", "XG27ACDMS", "(model(XG27ACDMS)vcp(10 DC(00 01 02) EF))",
                "10=50/100 DC=1/2 EF=177/535");
    add_monitor("b", "XG27ACDMS", "(model(XG27ACDMS)vcp(10 EF))", "10=70/100 EF=177/535");
    server_start();
}
static void end(void) {
    server_stop();
    clear_desk();
}

// ---- callers

static const char *ask(const char *line) {
    return ipc_send_line(&arena, line, 5000);
}
static Socket call_server(void) {
    Endpoint e;
    CHECK(endpoint_read(&e));
    Socket s = ipc_connect(&e, 1000);
    CHECK(s != NO_SOCKET);
    return s;
}
// Without the token, unless it is in the line.
static const char *say(const char *line, size_t len) {
    Socket s = call_server();
    socket_write(s, line, len);
    const char *answer = socket_read_line(&arena, s, IPC_MAX_ANSWER, 5000);
    socket_close(s);
    return answer;
}

// ---- a second start of the app

static void check_show(const char *command, bool ok, int monitor, const char *page) {
    MonitorHandle got_monitor;
    const char *got_page;
    CHECK(show_command_parse(&arena, command, &got_monitor, &got_page) == ok);
    if (!ok) return;
    CHECK(got_monitor == monitor);
    CHECK_TEXT(got_page, page);
}
static void test_show_commands(void) {
    check_show("SHOW", true, NO_MONITOR, NULL);
    check_show("SHOW 2", true, 2, NULL);
    check_show("SHOW m=1 p=hotkeys", true, 1, "hotkeys");
    check_show("SHOW  m=0   p=profiles", true, 0, "profiles");
    check_show("SHOW p=proart", true, NO_MONITOR, "proart");
    static const char *const BAD[] = {
        "SHOW nope", "QUIT", "SHOW m=x", "SHOW m=-1", "SHOWN", "SHOW m=99999999999", "show", ""};
    for (size_t i = 0; i < COUNT(BAD); i++)
        check_show(BAD[i], false, 0, NULL);
}

static void test_second_start(void) {
    CHECK(!server_show_running(NO_MONITOR, NULL, false));
    begin();
    CHECK(server_show_running(NO_MONITOR, NULL, false));
    CHECK_TEXT(ask("PING"), "OK");
    CHECK_TEXT(take_notes(&arena), "");
    CHECK(server_show_running(1, " hotkeys ", true));
    CHECK_TEXT(take_notes_with(&arena, "show"), "show 1 hotkeys; ");
    CHECK(server_show_running(NO_MONITOR, "", true));
    CHECK_TEXT(take_notes_with(&arena, "show"), "show -1 none; ");
    server_start(); // it runs already
    CHECK(server_show_running(NO_MONITOR, NULL, false));
    end();
    Endpoint e;
    CHECK(!endpoint_read(&e) && !server_show_running(NO_MONITOR, NULL, false));
    server_stop();
}

// ---- the tool

static void test_questions(void) {
    begin();
    CHECK_TEXT(ask("CLI {\"cmd\":\"list\"}"),
               "{\"ok\":true,\"monitors\":["
               "{\"index\":0,\"model\":\"XG27ACDMS\",\"id\":\"a\",\"manufacturer\":\"AUS\","
               "\"product_line\":\"Gaming\",\"is_asus\":true,\"is_oled\":true},"
               "{\"index\":1,\"model\":\"XG27ACDMS\",\"id\":\"b\",\"manufacturer\":\"AUS\","
               "\"product_line\":\"Gaming\",\"is_asus\":true,\"is_oled\":true}]}");
    CHECK(str_starts(ask("CLI {\"cmd\":\"status\",\"all\":true}"), "{\"ok\":true"));
    CHECK(str_starts(ask("CLI {\"cmd\":\"get\",\"feature\":\"brightness\"}"), "{\"ok\":true"));
    CHECK_TEXT(take_notes(&arena), "");
    CHECK_TEXT(ask("CLI {\"cmd\":\"get\",\"feature\":\"nope\"}"),
               "{\"ok\":false,\"error\":\"unknown feature 'nope', see 'features --all'\"}");

    // What it changes, the service has to read again. It does so after the answer.
    static const char SET[] =
        "CLI {\"cmd\":\"set\",\"display\":\"all\",\"feature\":\"brightness\",\"value\":\"61\"}";
    CHECK(str_starts(ask(SET), "{\"ok\":true"));
    CHECK(value_of(0, VCP_BRIGHTNESS) == 61 && value_of(1, VCP_BRIGHTNESS) == 61);
    CHECK_TEXT(take_notes_with(&arena, "up 1"), "follow up 0 brightness; follow up 1 brightness; ");
    // Also when a later monitor fails.
    wires[1].is_silent = true;
    CHECK(str_starts(ask(SET), "{\"ok\":false"));
    CHECK_TEXT(take_notes_with(&arena, "up 0"), "follow up 0 brightness; ");

    static const char *const BAD[] = {"CLI {", "CLI {}", "CLI 5", "CLI {\"cmd\":\"set\"}",
                                      "CLI {\"cmd\":\"reboot\"}"};
    for (size_t i = 0; i < COUNT(BAD); i++)
        CHECK(str_starts(ask(BAD[i]), "{\"ok\":false,\"error\":\"invalid CLI request: "));
    end();
}

// ---- everybody else

static void test_strangers(void) {
    begin();
    static const char *const LINES[] = {
        "PING\n",     "AUTH 0123 PING\n",         "AUTH  PING\n", "SHOW\n", "\n",
        "\xFF\xFE\n", "CLI {\"cmd\":\"list\"}\n",
    };
    for (size_t i = 0; i < COUNT(LINES); i++)
        CHECK_TEXT(say(LINES[i], strlen(LINES[i])), NULL);
    CHECK(!ask("QUIT") && !ask("SHOW nope") && !ask("ping"));
    size_t too_much = IPC_MAX_QUESTION + 4096;
    char *endless = arena_alloc(&arena, too_much);
    memset(endless, 'A', too_much);
    CHECK_TEXT(say(endless, too_much), NULL);
    CHECK_TEXT(take_notes(&arena), "");

    // Somebody who says nothing holds the line for half a second. The next one waits for that.
    Socket silent = call_server();
    u64 before = now_ms();
    CHECK(server_show_running(NO_MONITOR, NULL, false));
    CHECK(now_ms() - before < 3000);
    socket_close(silent);
    end();
}

// ---- no answer

static const char SET_ALL[] =
    "CLI {\"cmd\":\"set\",\"display\":\"all\",\"feature\":\"brightness\",\"value\":\"33\"}";

static const char *answer_when_stopped;
static void ask_and_wait(void *unused) {
    (void)unused;
    Arena t = {0};
    const char *answer = ipc_send_line(&t, SET_ALL, 5000);
    answer_when_stopped = answer ? str_dup(&arena, answer) : NULL;
    arena_release(&t);
}

static void wait_for_call(void) {
    for (int i = 0; i < 5000 && !service.waiting; i++)
        sleep_ms(1);
    CHECK(service.waiting);
}

// The one who gave up was told that it failed, so it must not happen later.
static void test_caller_who_left(void) {
    begin();
    service.is_busy = true;
    Thread first;
    CHECK(thread_start(&first, ask_and_wait, NULL));
    wait_for_call();
    CHECK(!ipc_send_line(&arena, SET_ALL, 50));
    Call *call = service.waiting;
    service.waiting = NULL;
    service.is_busy = false;
    call_answer(call, NULL);
    thread_join(first);
    // Whoever comes next is served after the one who left.
    CHECK_TEXT(ask("PING"), "OK");
    CHECK(value_of(0, VCP_BRIGHTNESS) == 50 && value_of(1, VCP_BRIGHTNESS) == 70);
    end();
}

static void test_no_answer(void) {
    static const char TIMED_OUT[] = "{\"ok\":false,\"error\":\"daemon timed out\"}";
    begin();
    service.has_ended = true;
    CHECK_TEXT(ask("CLI {\"cmd\":\"list\"}"), TIMED_OUT);

    // The app ends while the tool waits. What the service does with the question after that has
    // nobody to go to, so nothing is changed, and nothing may leak.
    service.has_ended = false;
    service.is_busy = true;
    Thread caller;
    CHECK(thread_start(&caller, ask_and_wait, NULL));
    wait_for_call();
    server_stop();
    thread_join(caller);
    CHECK_TEXT(answer_when_stopped, TIMED_OUT);
    if (service.waiting) calls_answer(&desk, service.waiting);
    service.waiting = NULL;
    CHECK(value_of(0, VCP_BRIGHTNESS) == 50 && value_of(1, VCP_BRIGHTNESS) == 70);
    clear_desk();
}

int main(void) {
    const char *home = use_private_home(&arena);
    test_show_commands();
    test_second_start();
    test_questions();
    test_strangers();
    test_caller_who_left();
    test_no_answer();
    remove_folder(&arena, home);
    arena_release(&arena);
    return failures != 0;
}
