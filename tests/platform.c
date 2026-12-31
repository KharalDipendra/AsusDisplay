// Settings files, the connection between the app and the command-line tool, colour profiles and
// display settings.
#include "base/folders.h"
#include "monitor/catalog.h"
#include "remote/connection.h"
#include "system/icc.h"
#include "system/os_controls.h"
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static int g_failed;
static Arena g_arena;
static char *g_box; // everything these tests write is in here

static void check(bool ok, const char *what, const char *detail) {
    if (ok) return;
    err_fmt("FAILED: %s: %s\n", what, detail);
    g_failed++;
}
static void check_text(const char *got, const char *want, const char *what) {
    check(str_eq(got, want), what,
          str_fmt(&g_arena, "got \"%s\", expected \"%s\"", got ? got : "(null)",
                  want ? want : "(null)"));
}
static char *in_box(const char *name) {
    return path_join(&g_arena, g_box, name);
}

#ifdef _WIN32
static const char *const CONFIG_BASE = "APPDATA", *const CONFIG_HOME = "USERPROFILE";
static void set_variable(const char *name, const char *value) {
    SetEnvironmentVariableW(utf16(&g_arena, name), value ? utf16(&g_arena, value) : NULL);
}
static void remove_tree(const char *path) {
    StrList names = list_dir(&g_arena, path);
    for (size_t i = 0; i < names.len; i++) {
        char *entry = path_join(&g_arena, path, names.at[i]);
        if (path_is_dir(entry))
            remove_tree(entry);
        else
            remove_file(entry);
    }
    RemoveDirectoryW(wide_path(path));
}
#else
static const char *const CONFIG_BASE = "XDG_CONFIG_HOME", *const CONFIG_HOME = "HOME";
static void set_variable(const char *name, const char *value) {
    if (value)
        setenv(name, value, 1);
    else
        unsetenv(name);
}
static void remove_tree(const char *path) {
    proc_run(&g_arena, (const char *[]){"/bin/rm", "-r", "--", path, NULL}, 10000);
}
#endif

static bool make_box(void) {
    u32 number;
    random_bytes(&number, sizeof number);
    g_box = path_join(&g_arena, temp_dir(&g_arena),
                      str_fmt(&g_arena, "asusdisplay-test-%08x", number));
    return !path_exists(g_box) && make_dirs(g_box, NULL);
}

// ---- settings files

static void test_config_dir(void) {
    set_variable(CONFIG_BASE, in_box("config é"));
    check_text(config_dir(&g_arena), path_join(&g_arena, in_box("config é"), "asusdisplay"),
               "config folder");
    check(path_is_dir(config_dir(&g_arena)), "config folder", "not created");
    set_variable(CONFIG_BASE, "");
    set_variable(CONFIG_HOME, in_box("home"));
    check_text(config_dir(&g_arena),
               path_join(&g_arena, path_join(&g_arena, in_box("home"), ".config"), "asusdisplay"),
               "config folder in the home folder");
    check(path_is_dir(config_dir(&g_arena)), "config folder in the home folder", "not created");
    set_variable(CONFIG_BASE, in_box("config"));
}

static void test_json_files(void) {
    static const struct {
        const char *text;
        size_t len;
        bool ok;
    } files[] = {
        {"{\"a\":1}", 7, true},
        {"[1,2]\n\n", 7, true},
        {"{\"a\":\"\xEF\xBF\xBD\"}", 11, true},
        {"{\"a\":1", 6, false},
        {"", 0, false},
        {"{\"a\":\"\xFF\"}", 9, false},
        {"{\"a\":1}\0", 8, false},
        {"\xEF\xBB\xBF{}", 5, false},
    };
    Err err = {0};
    for (size_t i = 0; i < COUNT(files); i++) {
        write_bytes(config_path(&g_arena, "file.json"), files[i].text, files[i].len, NULL);
        check((load_json(&g_arena, "file.json") != NULL) == files[i].ok, "settings file",
              files[i].text);
    }
    check(!load_json(&g_arena, "none.json"), "settings file", "one that does not exist was read");

    Json *j = json_parse(&g_arena, "{\"b\":[1,2.5,\"é\"],\"a\":{}}", NULL);
    check(save_json("saved.json", j, &err), "save", err.msg);
    check_text(read_text(&g_arena, config_path(&g_arena, "saved.json")),
               "{\n  \"b\": [\n    1,\n    2.5,\n    \"é\"\n  ],\n  \"a\": {}\n}", "saved text");
    check_text(json_text(&g_arena, load_json(&g_arena, "saved.json"), false),
               "{\"b\":[1,2.5,\"é\"],\"a\":{}}", "saved and loaded");
    check(write_json(in_box("new/folder/file.json"), j, &err), "write into a new folder", err.msg);
    check(!write_json(path_join(&g_arena, config_path(&g_arena, "saved.json"), "x.json"), j, &err),
          "write", "a file was used as a folder");
    check(str_starts(err.msg, config_path(&g_arena, "saved.json")), "reason names the folder",
          err.msg);
}

// The settings people have must survive whatever happens while they are written: the old file stays
// until the new one is complete.
static void test_replacing_files(void) {
    const char *path = in_box("replaced.json");
    Json *before = json_parse(&g_arena, "{\"a\":1}", NULL),
         *after = json_parse(&g_arena, "{\"a\":2}", NULL);
    Err err = {0};
    check(write_json(path, before, &err) && write_json(path, after, &err), "write twice", err.msg);
    check_text(read_text(&g_arena, path), "{\n  \"a\": 2\n}", "written twice");
#ifndef _WIN32
    const char *link_path = in_box("link.json");
    struct stat old_file, new_file;
    chmod(path, 0600);
    check(stat(path, &old_file) == 0 && symlink(path, link_path) == 0, "link", "not made");
    check(write_json(link_path, before, &err), "write through a link", err.msg);
    check(lstat(link_path, &new_file) == 0 && S_ISLNK(new_file.st_mode), "write through a link",
          "the link is gone");
    check_text(read_text(&g_arena, path), "{\n  \"a\": 1\n}", "written through a link");
    check(stat(path, &new_file) == 0 && new_file.st_ino != old_file.st_ino, "replace",
          "the old file was written over");
    check((new_file.st_mode & 0777) == 0600, "replace", "others may read the file now");
    char longest[251] = {0};
    memset(longest, 'x', sizeof longest - 1);
    for (int i = 0; i < 2; i++)
        check(write_json(in_box(longest), after, &err), "write to a long name", err.msg);
    check(write_json("/dev/null", after, &err) && !path_is_file("/dev/null"), "write to a device",
          err.msg);
#endif
    StrList names = list_dir(&g_arena, g_box);
    for (size_t i = 0; i < names.len; i++)
        check(!str_ends(names.at[i], ".tmp"), "left behind", names.at[i]);
}

// What is wrong and where, in the words of serde_json, which 1.2.x used: people may have looked
// them up.
static void test_json_errors(void) {
    static const struct {
        const char *text, *problem;
    } bad[] = {
        {"", "EOF while parsing a value at line 1 column 0"},
        {"\n\n", "EOF while parsing a value at line 3 column 0"},
        {"tru", "EOF while parsing a value at line 1 column 3"},
        {"-", "EOF while parsing a value at line 1 column 1"},
        {"1.", "EOF while parsing a value at line 1 column 2"},
        {"{\"a\":1,", "EOF while parsing a value at line 1 column 7"},
        {"[1", "EOF while parsing a list at line 1 column 2"},
        {"{\"a\"", "EOF while parsing an object at line 1 column 4"},
        {"\"abc", "EOF while parsing a string at line 1 column 4"},
        {"\"a\\u12\"", "EOF while parsing a string at line 1 column 7"},
        {"[1,]", "trailing comma at line 1 column 4"},
        {"{\"a\":1,}", "trailing comma at line 1 column 8"},
        {"[1 2]", "expected `,` or `]` at line 1 column 4"},
        {"[\n1,\n2\n3]", "expected `,` or `]` at line 4 column 1"},
        {"{\"a\":1]", "expected `,` or `}` at line 1 column 7"},
        {"{a:1}", "key must be a string at line 1 column 2"},
        {"+1", "expected value at line 1 column 1"},
        {"{\"a\"::1}", "expected value at line 1 column 6"},
        {"[é]", "expected value at line 1 column 2"},
        {"01", "invalid number at line 1 column 2"},
        {"1e999", "number out of range at line 1 column 5"},
        {"truex", "trailing characters at line 1 column 5"},
        {"[1]\nx", "trailing characters at line 2 column 1"},
        {"\"é\\q\"", "invalid escape at line 1 column 5"},
        {"\"\\u12g4\"", "invalid escape at line 1 column 7"},
        {"\"\\ud800\"", "unexpected end of hex escape at line 1 column 8"},
        {"\"\\udc00\"", "lone leading surrogate in hex escape at line 1 column 7"},
        {"\"a\nb\"",
         "control character (\\u0000-\\u001F) found while parsing a string at line 2 column 0"},
    };
    Err err;
    for (size_t i = 0; i < COUNT(bad); i++) {
        check(!json_parse(&g_arena, bad[i].text, &err), "json", bad[i].text);
        check_text(err.msg, bad[i].problem, bad[i].text);
    }
    char deep[129] = {0};
    memset(deep, '[', 128);
    check(!json_parse(&g_arena, deep, &err), "json", "accepted 128 levels");
    check_text(err.msg, "recursion limit exceeded at line 1 column 128", "128 levels");
}

static void test_numbers(void) { // the quick way must give the very same number as strtod
    static const char *const numbers[] = {"0",
                                          "-0",
                                          "-0.0",
                                          "0.4124",
                                          "6505",
                                          "0.1",
                                          "123456789012345",
                                          "1234567890123456",
                                          "0.123456789012345678",
                                          "9007199254740993",
                                          "1.",
                                          ".5",
                                          "1.5e3x",
                                          "0x10",
                                          "1..2",
                                          "-",
                                          "",
                                          "+1",
                                          "nan",
                                          "inf",
                                          "1e5",
                                          "0.000000000000001",
                                          "99999.9999999999"};
    for (size_t i = 0; i < COUNT(numbers); i++) {
        char *end, *wanted_end;
        double got = read_double(numbers[i], &end), wanted = strtod(numbers[i], &wanted_end);
        check(end == wanted_end && (memcmp(&got, &wanted, sizeof got) == 0 || got != got), "number",
              numbers[i]);
    }
}

// Windows takes a path of more than 260 characters only in a form of its own.
static void test_long_path(void) {
    enum { NAME = 120 };
    char name[NAME + 1];
    memset(name, 'n', NAME);
    name[NAME] = 0;
    char *folder = path_join(&g_arena, g_box, name),
         *file = path_join(&g_arena, path_join(&g_arena, folder, "."), name);
    char *deep = path_join(&g_arena, folder, str_fmt(&g_arena, "%s%s", name, name + NAME / 2));
    Err err = {0};
    check(make_dirs(folder, &err) && write_text(file, "one", &err) && rename_file(file, deep),
          "long path", err.msg);
    check_text(read_text(&g_arena, deep), "one", "file with a long path");
    check(path_is_file(deep) && remove_file(deep) && !path_exists(deep), "long path",
          "not removed");

    char *inner = path_join(&g_arena, path_join(&g_arena, folder, name), name);
    check(make_dirs(inner, &err) && make_dirs(inner, &err) && path_is_dir(inner),
          "folder with a long path", err.msg);
    check(write_text(path_join(&g_arena, inner, "file"), "two", &err),
          "file in a folder with a long path", err.msg);
    StrList names = list_dir(&g_arena, inner);
    check(names.len == 1 && str_eq(names.at[0], "file"), "folder with a long path",
          "its file is not listed");
}

static void test_make_dirs(void) {
    Err err = {0};
    check(make_dirs(in_box("a/b/c/"), &err) && path_is_dir(in_box("a/b/c")),
          "folders with a slash at the end", err.msg);
    check(write_text(in_box("file"), "", &err), "file", err.msg);
    check(!make_dirs(in_box("file"), NULL) && !make_dirs(in_box("file/a/b"), &err), "folders",
          "made below a file");
    check(str_starts(err.msg, in_box("file/a/b: ")), "folders below a file", err.msg);
}

// ---- child processes

#ifdef _WIN32
static const char *const HELLO[] = {"cmd", "/c", "echo hello&exit 3", NULL},
                         *const LASTING[] = {"cmd", "/c", "ping -n 6 127.0.0.1", NULL};
static const char *const HELLO_OUT = "hello\r\n";
#else
static const char *const HELLO[] = {"sh", "-c", "echo hello; exit 3", NULL}, *const LASTING[] = {
                                                                                 "sh", "-c",
                                                                                 "sleep 5; true",
                                                                                 NULL};
static const char *const HELLO_OUT = "hello\n";
#endif

static void test_programs(void) {
    ProcResult r = proc_run(&g_arena, HELLO, 20000);
    check(r.code == 3, "program", "its exit code is lost");
    check_text(r.out, HELLO_OUT, "output of a program");
    check(proc_run(&g_arena, (const char *[]){"no-such-program", NULL}, 1000).code == -1, "program",
          "one that does not exist was run");
    // Here the program waits for another one, which must not go on holding the pipe.
    u64 start = now_ms();
    r = proc_run(&g_arena, LASTING, 400);
    check(r.code == -1 && now_ms() - start < 3000, "program that takes too long",
          str_fmt(&g_arena, "%d after %d ms", r.code, (int)(now_ms() - start)));
#ifndef _WIN32
    char *late = in_box("late");
    proc_run(&g_arena,
             (const char *[]){"sh", "-c", "(sleep 1; echo x > \"$0\") & sleep 5", late, NULL}, 200);
    start = now_ms();
    r = proc_run(&g_arena, (const char *[]){"sh", "-c", "exec >&-; exec sleep 5", NULL}, 400);
    check(r.code == -1 && now_ms() - start < 3000, "program that closes its output",
          "it was waited for beyond the limit");
    sleep_ms(900);
    check(!path_exists(late), "program that takes too long", "what it had started went on");
#endif
}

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
        check(endpoint_parse(good[i].text, &e) && e.port == good[i].port, "address", good[i].text);
        check_text(e.token, good[i].token, "token");
    }
    for (size_t i = 0; i < COUNT(bad); i++)
        check(!endpoint_parse(bad[i], &e), "address accepted", bad[i]);

    Err err = {0};
    check(!endpoint_write(1234, "", NULL), "address file", "written without a token");
    check(endpoint_write(1234, "secret", &err), "address file", err.msg);
    check_text(read_text(&g_arena, config_path(&g_arena, "daemon.addr")), "127.0.0.1:1234 secret\n",
               "address file");
#ifndef _WIN32
    struct stat st;
    check(stat(config_path(&g_arena, "daemon.addr"), &st) == 0 && (st.st_mode & 0777) == 0600,
          "address file", "others can read the token");
#endif
    check(endpoint_read(&e) && e.port == 1234 && str_eq(e.token, "secret"), "address file",
          "read back");
    endpoint_remove();
    check(!endpoint_read(&e), "address file", "not removed");
}

static void test_token(void) {
    char one[33], two[33];
    check(token_make(one) && token_make(two), "token", "not made");
    check(strlen(one) == 32 && strspn(one, "0123456789abcdef") == 32, "token", one);
    check(!str_eq(one, two), "token", "not random");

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
        check_text(auth_strip(cases[i].line, cases[i].token), cases[i].command, cases[i].line);
}

// ---- the connection

typedef enum { ANSWER, SILENT, SLOW, HANG_UP, TOO_LONG, NOT_A_REPLY, NO_LINE_END } Behaviour;
typedef struct {
    Socket listener;
    char token[33];
    Behaviour behaviour;
    char *received;
    Arena arena;
} Server;

static void serve_one(void *arg) {
    Server *server = arg;
    Socket s = ipc_accept(server->listener);
    if (s == NO_SOCKET) return;
    char *line = socket_read_line(&server->arena, s, 1000);
    server->received = line ? str_dup(&server->arena, auth_strip(line, server->token)) : NULL;
    static char filler[IPC_MAX_LINE];
    memset(filler, 'x', sizeof filler);
    switch (server->behaviour) {
    case ANSWER: socket_write(s, "{\"ok\":true,\"items\":[]}\n", 23); break;
    case SILENT: sleep_ms(600); break;
    case SLOW:
        for (int i = 0; i < 12 && socket_write(s, "{", 1); i++)
            sleep_ms(50);
        break;
    case HANG_UP: break;
    case TOO_LONG:
        if (socket_write(s, filler, sizeof filler)) socket_write(s, "x\n", 2);
        break;
    case NOT_A_REPLY: socket_write(s, "{\"ok\":1}\n", 9); break;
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
        {SILENT, NULL},
        {SLOW, NULL},
        {HANG_UP, NULL},
        {TOO_LONG, NULL},
        {NOT_A_REPLY, NULL},
        {NO_LINE_END, "{\"ok\":false}"},
    };
    Server server = {0};
    u16 port = 0;
    Json *request = json_parse(
        &g_arena, "{\"cmd\":\"get\",\"display\":null,\"feature\":\"brightness é\"}", NULL);
    server.listener = ipc_listen(&port);
    check(server.listener != NO_SOCKET && token_make(server.token)
              && endpoint_write(port, server.token, NULL),
          "listener", "not started");
    if (server.listener == NO_SOCKET) return;
    for (size_t i = 0; i < COUNT(cases); i++) {
        Thread t;
        server.behaviour = cases[i].behaviour;
        if (!thread_start(&t, serve_one, &server)) {
            check(false, "thread", "not started");
            break;
        }
        u64 start = now_ms();
        Json *reply = ipc_request(&g_arena, request, 300);
        u64 took = now_ms() - start;
        thread_join(t);
        char *name = str_fmt(&g_arena, "server behaviour %zu", i);
        check_text(reply ? json_text(&g_arena, reply, false) : NULL, cases[i].reply, name);
        check(took < 550, name, "blocked for longer than the timeout");
        check_text(server.received,
                   "CLI {\"cmd\":\"get\",\"display\":null,\"feature\":\"brightness é\"}",
                   "request");
    }
    socket_close(server.listener);
    check(!ipc_request(&g_arena, request, 300), "closed port", "answered");
    endpoint_remove();
    check(!ipc_send_line(&g_arena, "PING", 300), "no address file", "answered");
    arena_release(&server.arena);
}

// ---- displays

static void test_orientation(void) {
    static const struct {
        u16 raw;
        int degrees;
    } known[] = {{1, 0},      {2, 90},   {3, 180},    {4, 270},
                 {0xF0, 270}, {0xF1, 0}, {0xF2, 180}, {0xF3, 90}};
    for (u32 raw = 0; raw <= UINT16_MAX; raw++) {
        int expected = -1;
        for (size_t i = 0; i < COUNT(known); i++)
            if (known[i].raw == (raw & 0xFF)) expected = known[i].degrees;
        if (orientation_degrees((u16)raw) != expected)
            check(false, "orientation", str_fmt(&g_arena, "0x%04X", raw));
    }
}

#ifndef _WIN32

// A stand-in for a desktop tool: prints `text`, or fails when it is NULL. What it was asked is
// added to "log".
static void fake_tool(const char *name, const char *text) {
    char *path = path_join(&g_arena, in_box("bin"), name);
    write_text(path,
               str_fmt(&g_arena, "#!/bin/sh\necho \"%s $*\" >> '%s'\n%s\ncat <<'END'\n%s\nEND\n",
                       name, in_box("log"), text ? "" : "exit 1", text ? text : ""),
               NULL);
    chmod(path, 0755);
}
static void check_log(const char *want, const char *what) {
    check_text(read_text(&g_arena, in_box("log")), want, what);
    remove_file(in_box("log"));
}
static const char *display_text(const OsDisplay *d) {
    return str_fmt(&g_arena, "%s %ux%u+%d+%d %u Hz %u%s", d->id, d->width, d->height, d->bounds.x,
                   d->bounds.y, d->refresh_hz, d->orientation, d->primary ? " primary" : "");
}

static void test_displays(void) {
    size_t count;
    fake_tool(
        "hyprctl",
        "[{\"name\":\"DP-1\",\"width\":2560,\"height\":1440,\"refreshRate\":143.97,\"x\":-10,\"y\":0,\"transform\":3,\"focused\":true},"
        "{\"name\":\"no size\"}, 5, {\"name\":\"DP-2\",\"width\":1920,\"height\":1080,\"transform\":9}]");
    OsDisplay *d = os_displays(&g_arena, &count);
    check(count == 2, "Hyprland displays", "wrong count");
    if (count == 2) {
        check_text(display_text(&d[0]), "DP-1 2560x1440+-10+0 144 Hz 270 primary", "Hyprland");
        check_text(display_text(&d[1]), "DP-2 1920x1080+0+0 60 Hz 0", "Hyprland defaults");
    }
    fake_tool("hyprctl", NULL);
    fake_tool(
        "xrandr",
        "Screen 0: minimum 320 x 200, current 4480 x 1440, maximum 16384 x 16384\n"
        "DP-1 connected primary 2560x1440+1920+0 (normal left inverted right x axis y axis) 597mm x 336mm\n   2560x1440     59.95*+ 143.97\n"
        "HDMI-1 disconnected (normal left inverted right x axis y axis)\nDP-2 connected (normal left)\nDP-3 connected 1080x1920+-1080+-20 left");
    d = os_displays(&g_arena, &count);
    check(count == 3, "X11 displays", "wrong count");
    if (count == 3) {
        check_text(display_text(&d[0]), "DP-1 2560x1440+1920+0 60 Hz 0 primary", "X11");
        check_text(display_text(&d[1]), "DP-2 1920x1080+0+0 60 Hz 0", "X11, switched off");
        check_text(display_text(&d[2]), "DP-3 1080x1920+-1080+-20 60 Hz 0",
                   "X11, left of the main screen");
    }
    check_log("hyprctl monitors -j\nhyprctl monitors -j\nxrandr --query\n", "display questions");
}

static void test_desktop_tools(void) {
    static const char *const tools[] = {
        "hyprctl", "xrandr", "kscreen-doctor", "gsettings", "plasma-apply-colorscheme", "colormgr"};
    Err err = {0};
    for (size_t i = 0; i < COUNT(tools); i++)
        fake_tool(tools[i], NULL);
    check(!os_rotate("x", "DP-1", 90, &err), "rotation", "worked without a tool");
    check_text(err.msg, "couldn't rotate DP-1 (tried xrandr, kscreen-doctor, hyprctl)", "rotation");
    check_log(
        "xrandr --output DP-1 --rotate right\nkscreen-doctor output.DP-1.rotation.right\nhyprctl keyword monitor DP-1,preferred,auto,1,transform,1\n",
        "rotation tools");
    check(!os_rotate("x", NULL, 90, &err)
              && str_eq(err.msg, "missing connector name for Linux rotation"),
          "rotation", err.msg);
    check(!os_rotate("x", "DP-1", 45, &err) && str_eq(err.msg, "unsupported orientation: 45"),
          "rotation", err.msg);
    check(!os_set_hdr("DP-1", true, &err), "HDR", "worked without a tool");
    check(!os_set_app_theme(false, &err), "theme", "worked without a tool");
    check_log(
        "kscreen-doctor output.DP-1.hdr.enable\ngsettings set org.gnome.desktop.interface color-scheme prefer-dark\n"
        "plasma-apply-colorscheme org.kde.breezedark.desktop\n",
        "HDR and theme tools");
    check(os_themes().app_light, "theme", "dark without a tool");
    fake_tool("gsettings", "'prefer-dark'");
    check(!os_themes().app_light && !os_themes().system_light, "theme", "dark one not seen");
}

static void test_icc(void) {
    static const char *const names[] = {"b.icc", "A.ICM", ".icc", "notes.txt", "c.icc.bak"};
    Err err = {0};
    make_dirs(in_box("source"), NULL);
    set_variable("HOME", in_box("home"));
    for (size_t i = 0; i < COUNT(names); i++) {
        char *source = path_join(&g_arena, in_box("source"), names[i]);
        write_text(source, names[i], NULL);
        char *dest = icc_install(&g_arena, source, &err);
        check(dest != NULL, "install a profile", err.msg);
        if (dest) check_text(read_text(&g_arena, dest), names[i], "installed profile");
    }
    make_dirs(in_box("home/.local/share/icc/folder.icc"), NULL);
    size_t mine = 0;
    StrList list = icc_list(&g_arena);
    for (size_t i = 0; i < list.len; i++)
        if (str_starts(list.at[i], in_box("home/"))) mine++;
    check(mine == 2, "profile list", list_join(&g_arena, &list, ", "));
    check(!icc_install(&g_arena, in_box("source"), &err)
              && !icc_install(&g_arena, "/dev/null", &err),
          "profile", "a folder or device was taken for one");
    check_text(err.msg, "ICC profile not found: /dev/null", "profile");
}

static void test_commands(void) {
    check_text(run_command(&g_arena, (const char *[]){"printf", "\n  a b \n\n", NULL}), "a b",
               "command output");
    check(!run_command(&g_arena, (const char *[]){"false", NULL}), "failing command",
          "gave a result");
    check(!run_command(&g_arena, (const char *[]){"no-such-program-here", NULL}), "missing command",
          "gave a result");
}

// A program that closes its output and stays must not hold us longer than one that keeps it open.
static void test_time_limit(void) {
    u64 start = now_ms();
    ProcResult r = proc_run(&g_arena, (const char *[]){"sh", "-c", "exec >&-; exec sleep 10", NULL},
                            200);
    check(r.code == -1 && now_ms() - start < 5000, "time limit", "a silent program was waited for");
}

#endif

int main(void) {
    if (!make_box()) {
        err_fmt("FAILED: no temporary folder\n");
        return 1;
    }
    test_config_dir();
    test_json_files();
    test_replacing_files();
    test_json_errors();
    test_numbers();
    test_long_path();
    test_make_dirs();
    test_programs();
    test_endpoint();
    test_token();
    test_connection();
    test_orientation();
#ifndef _WIN32
    make_dirs(in_box("bin"), NULL);
    set_variable("PATH", str_fmt(&g_arena, "%s:/usr/bin:/bin", in_box("bin")));
    test_displays();
    test_desktop_tools();
    test_icc();
    test_commands();
    test_time_limit();
#endif
    remove_tree(g_box);
    arena_release(&g_arena);
    return g_failed != 0;
}
