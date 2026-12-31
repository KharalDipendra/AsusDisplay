// Addresses and headers, and what is sent to and taken from a server, which is a thread of this
// program.

// First, because on Windows its system header has to come before <windows.h>.
#include "remote/socket.h"
#include "check.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/process.h"
#include "base/thread.h"
#include "online/http.h"
#include <stdatomic.h>
#include <string.h>

static Arena g_arena;
// For a loop over cases: says which one.
#define CHECK_CASE(ok, name) check(__FILE__, __LINE__, ok, name)

// ---- what is refused before anything is sent

static void test_good_urls(void) {
    static const struct {
        const char *text;
        bool https;
        const char *host;
        u16 port;
        const char *path;
    } cases[] = {
        {"https://github.com/a/b?c=d", true, "github.com", 443, "/a/b?c=d"},
        {"https://[::1]:8443/v1?x=1#sec", true, "::1", 8443, "/v1?x=1"},
        {"http://[2001:db8::1]/", false, "2001:db8::1", 80, "/"},
        {"https://github.com?foo=bar#baz", true, "github.com", 443, "/?foo=bar"},
        {"https://github.com#frag", true, "github.com", 443, "/"},
        {"http://127.0.0.1:65535", false, "127.0.0.1", 65535, "/"},
        {"https://example.com:0443/x@y", true, "example.com", 443, "/x@y"},
    };
    for (size_t i = 0; i < COUNT(cases); i++) {
        Url u;
        Err err = {0};
        if (!url_parse(&g_arena, cases[i].text, &u, &err)) {
            CHECK_CASE(false, cases[i].text);
            continue;
        }
        CHECK_CASE(u.https == cases[i].https && u.port == cases[i].port, cases[i].text);
        CHECK_TEXT(u.host, cases[i].host);
        CHECK_TEXT(u.path, cases[i].path);
    }
}

static void test_bad_urls(void) {
    static const char *const bad[] = {
        "",
        "ftp://github.com/a",
        "file:///etc/passwd",
        "javascript:alert(1)",
        "//github.com/a",
        "HTTPS://github.com",
        "https://",
        "https:///",
        "https://:443/",
        "https://?a=1",
        "https://#frag",
        "https://[]/",
        "https://[::1]:0/",
        "https://example.com:0/x",
        "https://example.com:65536/x",
        "https://example.com:4294967739/x",
        "https://example.com:+443/x",
        "https://example.com:-443/x",
        "https://example.com:/x",
        "https://github.com@evil.com/x",
        "https://user:pass@github.com/x",
        "https://[::1/a",
        "https://::1]/a",
        "https://[::1]evil/a",
        "https://[bad!]/a",
        "https://a:1:2/",
        "https://example.com/a b",
        "https://example.com/\r\nX-Inject: 1",
        "https://example.com/\nX-Inject: 1",
        "https://example.com/\tpath",
        "https://example.com/\u00A0nb",
        "https://example.com/\u2028",
        "https://example.com/\x7F",
    };
    for (size_t i = 0; i < COUNT(bad); i++) {
        Url u;
        CHECK_CASE(!url_parse(&g_arena, bad[i], &u, NULL), bad[i]);
    }
    Err err;
    http_get(&g_arena, "https://example.com:0/x", NULL, 0, 1, &err);
    CHECK_TEXT(err.msg, "invalid port in URL: https://example.com:0/x");
}

static void test_headers(void) {
    static const struct {
        HttpHeader header;
        bool ok;
    } cases[] = {
        {{"Accept", "application/json"}, true},
        {{"X", ""}, true},
        {{"", "v"}, false},
        {{"Bad:Name", "v"}, false},
        {{"Bad Name", "v"}, false},
        {{"Key\r\n", "v"}, false},
        {{"Key", "val\r\nEvil: 1"}, false},
        {{"Key", "val\nEvil: 1"}, false},
        {{"Key\x7F", "v"}, false},
    };
    for (size_t i = 0; i < COUNT(cases); i++)
        CHECK_CASE(http_headers_valid(&cases[i].header, 1, NULL) == cases[i].ok,
                   cases[i].header.name);
    // Refused before anything is sent, wherever the bad one stands.
    const HttpHeader mixed[] = {{"Accept", "x"}, {"Key", "a\nb"}};
    const HttpRequest request = {.text = "http://127.0.0.1:9/",
                                 .headers = mixed,
                                 .header_count = COUNT(mixed),
                                 .body = "{}",
                                 .timeout_s = 1};
    Err err;
    CHECK(!http_post_json(&g_arena, &request, &err));
    CHECK_TEXT(err.msg, "invalid HTTP header value for Key");
}

static void test_download_refusal(void) {
    const char *file = path_join(&g_arena, temp_dir(&g_arena), "asusdisplay-http-test");
    write_text(file, "keep", NULL);
    CHECK(!http_download("ftp://example.com/x", file, 1, NULL, NULL));
    CHECK_TEXT(read_text(&g_arena, file), "keep");
    remove_file(file);
}

// ---- the server

static Socket g_listener;
static u16 g_port;
static atomic_int g_connections, g_requests;

static const char *address(const char *path) {
    return str_fmt(&g_arena, "http://127.0.0.1:%u%s", g_port, path);
}

// Adds what comes next. False at the end of the connection.
static bool receive(Socket s, Buf *text) {
    char chunk[1024];
    if (socket_wait(s, POLLIN, 10000) <= 0) return false;
    int n = (int)recv(s, chunk, sizeof chunk, 0);
    if (n <= 0) return false;
    buf_putn(text, chunk, (size_t)n);
    return true;
}
// The head of a request and the body it announces. NULL when the caller is done.
static const char *read_request(Arena *a, Socket s) {
    Buf text = {.arena = a};
    const char *end;
    while (!(end = strstr(buf_str(&text), "\r\n\r\n")))
        if (!receive(s, &text)) return NULL;
    size_t length = 0, head = (size_t)(end + 4 - text.ptr);
    const char *field = str_findi(text.ptr, "content-length: ");
    if (field) length = strtoul(field + 16, NULL, 10);
    while (text.len < head + length)
        if (!receive(s, &text)) return NULL;
    return buf_str(&text);
}

static bool write_line(Socket s, const char *text) {
    return socket_write(s, text, strlen(text));
}
static bool answer_with(Arena *a, Socket s, int status, const char *body, bool send_body) {
    return write_line(s, str_fmt(a, "HTTP/1.1 %d X\r\nContent-Length: %zu\r\n\r\n%s", status,
                                 strlen(body), send_body ? body : ""));
}
// One byte now and then, for far longer than any test waits.
static bool trickle(Socket s) {
    if (!write_line(s, "HTTP/1.1 200 OK\r\nContent-Length: 1000\r\n\r\n")) return false;
    for (int i = 0; i < 100; i++) {
        if (!write_line(s, "x")) return false;
        sleep_ms(100);
    }
    return false;
}

#ifndef _WIN32
// Every user of the computer can read the command lines of all processes.
static bool is_on_a_command_line(Arena *a, const char *text) {
    StrList names = list_dir(a, "/proc");
    for (size_t i = 0; i < names.len; i++) {
        FILE *file = fopen(str_fmt(a, "/proc/%s/cmdline", names.at[i]), "r");
        char args[4096];
        size_t len = file ? fread(args, 1, sizeof args, file) : 0;
        if (file) fclose(file);
        if (memmem(args, len, text, strlen(text))) return true;
    }
    return false;
}
#endif

static bool answer(Arena *a, Socket s, const char *request) {
    const char *path = strchr(request, ' ') + 1;
    bool is_get = !str_starts(request, "HEAD");
    atomic_fetch_add(&g_requests, 1);
    if (str_starts(path, "/slow")) return trickle(s);
    if (str_starts(path, "/hang")) return false;
#ifndef _WIN32
    if (str_starts(path, "/echo")) CHECK(!is_on_a_command_line(a, "s3cret-key"));
#endif
    if (str_starts(path, "/echo")) return answer_with(a, s, 200, request, true);
    return answer_with(a, s, atoi(path + 1), "body", is_get);
}

static void serve(void *unused) {
    (void)unused;
    for (Socket s; (s = ipc_accept(g_listener)) != NO_SOCKET; socket_close(s)) {
        Arena a = {0};
        atomic_fetch_add(&g_connections, 1);
        for (const char *request; (request = read_request(&a, s)) && answer(&a, s, request);) {
        }
        arena_release(&a);
    }
}

// ---- with the server

static void test_get_and_post(void) {
    Err err = {0};
    CHECK_TEXT(http_get(&g_arena, address("/200"), NULL, 0, 5, &err), "body");
    CHECK(!http_get(&g_arena, address("/404"), NULL, 0, 5, &err) && str_findi(err.msg, "404"));
    const HttpHeader headers[] = {{"X-Key", "s3cret-key"}, {"X-More", "a \"b\" @c"}};
    HttpRequest r = {.text = address("/echo?x=1"),
                     .headers = headers,
                     .header_count = COUNT(headers),
                     .body = "{\"a\":\"\u00E9\"}",
                     .timeout_s = 5};
    const char *sent = http_post_json(&g_arena, &r, &err);
    CHECK(sent && str_starts(sent, "POST /echo?x=1 HTTP/1.1\r\n"));
    CHECK(sent && strstr(sent, "\r\nX-Key: s3cret-key\r\n"));
    CHECK(sent && strstr(sent, "\r\nX-More: a \"b\" @c\r\n"));
    CHECK(sent && str_findi(sent, "\r\nContent-Type: application/json\r\n"));
    CHECK(sent && strstr(sent, "\r\n\r\n{\"a\":\"\u00E9\"}"));
}

static void test_find(void) {
    size_t found = 9;
    Err err = {0};
    const char *const mixed[] = {address("/404"), address("/403"), address("/200"),
                                 address("/404")};
    int before = atomic_load(&g_connections);
    CHECK(http_find(mixed, COUNT(mixed), 5, &found, &err) == HTTP_FOUND && found == 2);
    CHECK(atomic_load(&g_connections) <= before + 1);
    CHECK(http_find(mixed, 2, 5, &found, &err) == HTTP_NOT_THERE);
    // A server in trouble has not said that the file is missing.
    const char *const busy[] = {address("/404"), address("/503"), address("/200")};
    CHECK(http_find(busy, COUNT(busy), 5, &found, &err) == HTTP_NO_ANSWER);
    CHECK(str_findi(err.msg, "503") != NULL);
    // What was found before the trouble counts.
    const char *const late[] = {address("/200"), address("/hang")};
    CHECK(http_find(late, COUNT(late), 5, &found, &err) == HTTP_FOUND && found == 0);
    err.msg[0] = 0;
    const char *const silent[] = {address("/404"), address("/hang"), address("/200")};
    CHECK(http_find(silent, COUNT(silent), 5, &found, &err) == HTTP_NO_ANSWER && *err.msg);
}

// The limit is for the whole transfer, however steadily something arrives.
static void test_slow_server(void) {
    const char *file = path_join(&g_arena, temp_dir(&g_arena), "asusdisplay-http-test");
    Err err = {0};
    u64 start = now_ms();
    CHECK(!http_download(address("/slow"), file, 1, NULL, &err) && *err.msg);
    CHECK(!path_exists(file));
    CHECK(now_ms() - start < 3000);
}

#ifndef _WIN32
// Nothing listens on port 1, so curl fails before there is any answer. Its reason must reach the
// person.
static void test_no_connection(void) {
    Err err;
    setenv("https_proxy", "http://127.0.0.1:1", 1);
    setenv("no_proxy", "", 1);
    CHECK(!http_get(&g_arena, "https://example.com/", NULL, 0, 5, &err));
    CHECK(str_findi(err.msg, "curl") && !str_findi(err.msg, "HTTP 0"));
}
#endif

static void test_with_server(void) {
    Thread server;
    g_listener = ipc_listen(&g_port);
    CHECK(g_listener != NO_SOCKET && thread_start(&server, serve, NULL));
    set_variable("http_proxy", NULL);
    set_variable("all_proxy", NULL);
    set_variable("ALL_PROXY", NULL);
    test_get_and_post();
    test_find();
    test_slow_server();
#ifndef _WIN32
    test_no_connection();
#endif
    socket_close(g_listener);
    thread_detach(server);
}

int main(void) {
    test_good_urls();
    test_bad_urls();
    test_headers();
    test_download_refusal();
#ifndef _WIN32
    if (!program_exists("curl")) {
        printf("skipped: no curl\n");
        return failures != 0;
    }
#endif
    test_with_server();
    return failures != 0;
}
