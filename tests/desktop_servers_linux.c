// What the window's side does together with a real X server and a real message bus, both of this
// test's own. Where the programs for them aren't installed, nothing is tested.
#include "check.h"
#include "base/clock.h"
#include "bus/dbus.h"
#include "desktop/clipboard.h"
#include "desktop/desktop_linux.h"
#include "desktop/tray.h"
#include "desktop/x11/x11.h"
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>

// ---- servers

static void stop(pid_t child) {
    if (child <= 0) return;
    kill(child, SIGKILL);
    waitpid(child, NULL, 0);
}

static bool line_from(int fd, char *out, size_t size) {
    enum { PATIENCE_MS = 10000 };
    size_t len = 0;
    while (len + 1 < size && poll(&(struct pollfd){fd, POLLIN, 0}, 1, PATIENCE_MS) > 0) {
        if (read(fd, out + len, 1) != 1 || out[len] == '\n') break;
        len++;
    }
    out[len] = 0;
    return len > 0;
}

// Starts a server that writes where it can be reached to descriptor 3, and returns that.
static pid_t start_server(const char *const argv[], char *where, size_t size) {
    enum { REPORT = 3 };
    int report[2];
    if (pipe(report)) return -1;
    pid_t child = fork();
    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL); // also when the test itself crashes
        int nowhere = open("/dev/null", O_RDWR);
        dup2(nowhere, 1);
        dup2(nowhere, 2);
        dup2(report[1], REPORT);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    close(report[1]);
    bool runs = line_from(report[0], where, size);
    close(report[0]);
    if (runs) return child;
    stop(child);
    return -1;
}

static pid_t start_x_server(void) {
    char number[16], display[20];
    const char *const argv[] = {"Xvfb",       "-displayfd", "3",   "-screen",  "0",
                                "800x600x24", "-nolisten",  "tcp", "-noreset", NULL};
    pid_t server = start_server(argv, number, sizeof number);
    snprintf(display, sizeof display, ":%s", number);
    if (server > 0) setenv("DISPLAY", display, 1);
    return server;
}

static pid_t start_bus(void) {
    char address[256];
    const char *const argv[] = {"dbus-daemon", "--session", "--nofork", "--print-address=3", NULL};
    pid_t server = start_server(argv, address, sizeof address);
    if (server > 0) setenv("DBUS_SESSION_BUS_ADDRESS", address, 1);
    return server;
}

// ---- the clipboard

enum { ANSWERS, NEVER_ANSWERS };

// Another program that has copied something.
static pid_t start_copier(int behaviour) {
    int ready[2];
    char line[8];
    if (pipe(ready)) return -1;
    pid_t child = fork();
    if (child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (!x11_start(X11_FOR_EVERYTHING, NULL)) _exit(1);
        x11_clipboard_set("copied");
        if (write(ready[1], "ok\n", 3) != 3) _exit(1);
        while (behaviour == NEVER_ANSWERS)
            pause();
        while (!x11_gone()) {
            x11_handle_events();
            x11_flush();
            poll(&(struct pollfd){x11_socket(), POLLIN, 0}, 1, 1000);
        }
        _exit(0);
    }
    close(ready[1]);
    line_from(ready[0], line, sizeof line);
    close(ready[0]);
    return child;
}

static void test_clipboard(void) {
    Arena a = {0};
    Err err;
    CHECK_CASE(desktop_start("test", &err), err.msg);
    pid_t copier = start_copier(ANSWERS);
    CHECK_TEXT(clipboard_get(&a), "copied");
    stop(copier);

    // While something else waits for the app, too.
    copier = start_copier(NEVER_ANSWERS);
    push_event((DesktopEvent){.kind = EV_THEME});
    u64 start = now_ms();
    clock_t work = clock();
    CHECK(!clipboard_get(&a));
    CHECK(now_ms() - start >= 900 && now_ms() - start < 5000);
    CHECK_CASE((clock() - work) * 1000 / CLOCKS_PER_SEC < 200, "waiting takes no work");
    stop(copier);
    desktop_stop();
    arena_release(&a);
}

// ---- shortcuts under Wayland, where an X server only runs beside it

enum { LEFT_CTRL = 37 };

static void move_key(int keycode, bool down) {
    enum { FAKE_INPUT = 2, KEY_GOES_DOWN = 2, KEY_GOES_UP = 3 };
    u32 what = down ? KEY_GOES_DOWN : KEY_GOES_UP;
    x_call(x_query_extension("XTEST").major, FAKE_INPUT, what | (u32)keycode << 8, 0, 0, 0, 0, 0, 0,
           0);
}

static void press_shortcut(void) {
    int key = x11.shortcuts.at[0].keycode;
    move_key(LEFT_CTRL, true);
    move_key(key, true);
    move_key(key, false);
    move_key(LEFT_CTRL, false);
    x_flush();
}

// How many times shortcuts come in this time.
static int count_shortcuts(u32 ms) {
    DesktopEvent e;
    int count = 0;
    x_flush();
    for (u64 end = now_ms() + ms; now_ms() < end; sleep_ms(5)) {
        x11_handle_events();
        while (queue_pop(&desktop.events, &e))
            count += e.kind == EV_SHORTCUT;
    }
    return count;
}

static bool shortcut_arrives(void) {
    DesktopEvent e;
    press_shortcut();
    for (int i = 0; i < 100 && !event_waiting(EV_SHORTCUT); i++) {
        x11_handle_events();
        sleep_ms(10);
    }
    bool came = event_waiting(EV_SHORTCUT);
    while (queue_pop(&desktop.events, &e))
        ;
    return came;
}

// The first shortcut is held down until the server has repeated it, which begins after 660 ms.
static int count_while_held(void) {
    int key = x11.shortcuts.at[0].keycode;
    move_key(LEFT_CTRL, true);
    move_key(key, true);
    int count = count_shortcuts(1000);
    move_key(key, false);
    move_key(LEFT_CTRL, false);
    count_shortcuts(50);
    return count;
}

// Rolls from one key to the next, so that the first comes up when the second is already down.
static int count_after_roll(void) {
    int first = x11.shortcuts.at[0].keycode, second = x11.shortcuts.at[1].keycode;
    move_key(LEFT_CTRL, true);
    move_key(first, true);
    move_key(second, true);
    move_key(first, false);
    move_key(second, false);
    int count = count_shortcuts(100);
    move_key(second, true);
    move_key(second, false);
    count += count_shortcuts(100);
    move_key(LEFT_CTRL, false);
    x_flush();
    return count;
}

static void test_held_shortcuts(void) {
    Err err;
    desktop.display = DISPLAY_X11;
    CHECK_CASE(x11_start(X11_FOR_SHORTCUTS, &err), err.msg);
    CHECK(x11_shortcut_register(1, MOD_CTRL, KEY_F9, false, &err));
    CHECK_CASE(count_while_held() > 2, "one that moves a value comes again");
    x11_shortcut_unregister(1);
    CHECK(x11_shortcut_register(1, MOD_CTRL, KEY_F9, true, &err));
    CHECK(x11_shortcut_register(2, MOD_CTRL, KEY_F10, true, &err));
    CHECK_CASE(count_while_held() == 1, "one that switches comes once");
    CHECK_CASE(count_while_held() == 1, "and once more when pressed again");
    CHECK_CASE(count_after_roll() == 3, "none is lost when two keys overlap");
    x11_stop();
    desktop.display = DISPLAY_NONE;
}

static pid_t test_x_server_comes_back(pid_t server) {
    Err err;
    desktop.display = DISPLAY_WAYLAND; // without a compositor: only the X side is looked at
    CHECK_CASE(x11_start(X11_FOR_SHORTCUTS, &err), err.msg);
    CHECK_CASE(x11_shortcut_register(1, MOD_CTRL, KEY_F9, false, &err), err.msg);
    CHECK(shortcut_arrives());
    CHECK(display_next_timer() == -1);

    stop(server);
    while (x11_handle_events())
        ;
    CHECK(x11_gone());
    int wait = display_next_timer();
    CHECK_CASE(wait > 500 && wait <= 1000, "it is tried again after a second");
    server = start_x_server();
    sleep_ms((u32)wait + 10);
    CHECK(display_next_timer() == 0);
    display_run_timers();
    CHECK(!x11_gone() && display_next_timer() == -1);
    CHECK(shortcut_arrives());
    x11_stop();
    desktop.display = DISPLAY_NONE;
    return server;
}

// ---- the tray

static void pump(int ms) {
    DesktopEvent e;
    for (u64 end = now_ms() + (u64)ms; now_ms() < end;)
        desktop_next_event(&e, 5);
}

// Plays the panel: takes the tray's name, and the first icon that is offered.
static void take_icon(DBus *panel) {
    enum { DO_NOT_QUEUE = 4 };
    DBusMessage m;
    CHECK(dbus_open_session(panel, NULL));
    dbus_begin_call(panel, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "RequestName", "su");
    put_text(&panel->out, "org.kde.StatusNotifierWatcher");
    put_u32(&panel->out, DO_NOT_QUEUE);
    dbus_send(panel);
    for (int i = 0; i < 100; i++) {
        pump(10);
        while (dbus_next(panel, &m)) {
            if (!str_eq(m.member, "RegisterStatusNotifierItem")) continue;
            dbus_begin_reply(panel, &m, "");
            dbus_send(panel);
            pump(100);
            return;
        }
    }
    CHECK_CASE(false, "no icon was offered");
}

static bool show_icon(void) {
    static const u32 PICTURE[4];
    static const TrayItem ITEMS[] = {{.id = 1, .label = "Show"}};
    return tray_show(PICTURE, 2, (TrayText){"a", "b", "c"}, ITEMS, COUNT(ITEMS));
}

static void test_tray(void) {
    Err err;
    DBus panel = {.fd = -1};
    CHECK_CASE(desktop_start("test", &err), err.msg);
    CHECK(!show_icon());
    pump(100);
    CHECK_CASE(!tray_is_shown() && !show_icon(), "nobody shows it");
    take_icon(&panel);
    CHECK_CASE(tray_is_shown() && show_icon(), "a panel has started");
    dbus_close(&panel);
    pump(100);
    CHECK_CASE(!tray_is_shown() && !show_icon(), "the panel has ended");
    tray_hide();
    desktop_stop();
}

int main(void) {
    unsetenv("WAYLAND_DISPLAY");
    setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nowhere", 1);
    pid_t server = start_x_server(), bus = start_bus();
    if (server > 0) {
        test_clipboard();
        test_held_shortcuts();
        server = test_x_server_comes_back(server);
    }
    if (server > 0 && bus > 0) test_tray();
    stop(server);
    stop(bus);
    if (server <= 0 || bus <= 0) puts("Xvfb or dbus-daemon is missing: not everything was tested");
    if (!failures) puts("ok");
    return failures != 0;
}
