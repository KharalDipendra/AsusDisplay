// Start-up and the loop: one poll() on the display server's socket, the message buses and a wake-up descriptor.
#include "desktop_linux.h"
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/eventfd.h>
#include <unistd.h>

Desktop desktop = {.x = {.fd = -1, .dead = true}};
static int wake_fd = -1;
static bool woken;                                                    // desktop_wake() was called and nobody has been told yet
static volatile sig_atomic_t asked_to_quit;

bool display_gone(void) { return desktop.wayland ? wl_gone() : desktop.x.dead; }

// ---------------------------------------------------------------- the queue

static EventQueue queue;
bool event_waiting(EventKind kind) { return queue_have(&queue, kind); }

void push_event(Event e) { queue_push(&queue, e); }
static bool pop_event(Event *out) {
    if (!queue_pop(&queue, out)) return false;
    if (out->kind == EV_RESIZE) window_apply_size(out->w, out->h);
    return true;
}

int count_clicks(int button, int x, int y, u32 time) {
    static struct { int button, x, y, clicks; u32 time; } last;
    int reach = (int)(5 * the_window.scale);
    bool soon = time - last.time <= (u32)desktop.settings.double_click_ms;
    bool again = button == last.button && soon && abs(x - last.x) <= reach && abs(y - last.y) <= reach;
    last.clicks = again ? last.clicks + 1 : 1;
    last.button = button;
    last.x = x;
    last.y = y;
    last.time = time;
    return last.clicks;
}

// ---------------------------------------------------------------- the loop

static void take_wake_up(void) {
    u64 count;
    if (read(wake_fd, &count, sizeof count) != sizeof count) return;
    dialog_program_check();
    if (!asked_to_quit) {
        woken = true;
        return;                                                       // a signal from here on wakes us once more
    }
    asked_to_quit = 0;
    push_event((Event){.kind = EV_QUIT});
}

static bool handle_displays(void) {
    bool any = desktop.wayland && wl_handle_events();
    return x_handle_events() || any;
}

bool pump_events(int timeout_ms) {
    if (display_gone()) return false;
    if (handle_displays()) return true;
    bus_read();
    if (queue.count) return true;
    if (desktop.wayland) wl_flush();
    x11_flush(&desktop.x);
    // poll() passes over descriptors of -1.
    struct pollfd fds[5] = {{.fd = wake_fd, .events = POLLIN}, {.fd = desktop.wayland ? wl_fd() : -1, .events = POLLIN},
                            {.fd = desktop.x.dead ? -1 : desktop.x.fd, .events = POLLIN}};
    int buses[2], n = 3, repeat = desktop.wayland ? wl_next_repeat() : -1;
    for (int i = 0, count = bus_fds(buses); i < count; i++) fds[n++] = (struct pollfd){.fd = buses[i], .events = POLLIN};
    bool repeats_first = repeat >= 0 && (timeout_ms < 0 || repeat < timeout_ms);
    int ready = poll(fds, (nfds_t)n, repeats_first ? repeat : timeout_ms);
    if (ready < 0 && errno == EINTR) return true;
    if (repeat >= 0) wl_repeat_key();
    if (ready <= 0) return repeats_first;
    if (fds[0].revents) take_wake_up();
    handle_displays();
    bus_read();
    return true;
}

bool desktop_next_event(Event *out, int timeout_ms) {
    u64 start = now_ms();
    for (int left = timeout_ms;;) {
        if (pop_event(out)) return true;
        if (display_gone()) return false;
        bool timed_out = !woken && !pump_events(left) && !display_gone();
        if (timed_out || (woken && !queue.count)) {
            woken = false;
            *out = (Event){.kind = EV_NONE};
            return true;
        }
        if (timeout_ms >= 0) left = (int)MAX((i64)(start + (u64)timeout_ms) - (i64)now_ms(), 0);
    }
}

void desktop_wake(void) {
    u64 one = 1;
    if (write(wake_fd, &one, sizeof one) < 0) return;                 // full means it is already set
}

// ---------------------------------------------------------------- start and stop

static void on_quit_signal(int number) {
    (void)number;
    int saved = errno;
    asked_to_quit = 1;
    desktop_wake();
    errno = saved;
}
// The first request to end becomes EV_QUIT; a second one ends the program at once.
static void watch_signals(void) {
    static const int signals[] = {SIGTERM, SIGINT, SIGHUP};
    for (size_t i = 0; i < COUNT(signals); i++) {
        struct sigaction old, action = {.sa_handler = on_quit_signal, .sa_flags = (int)SA_RESETHAND | SA_RESTART};
        if (sigaction(signals[i], NULL, &old) == 0 && old.sa_handler == SIG_DFL) sigaction(signals[i], &action, NULL);
    }
}

// What the menu that started us passed on. Taken out, because it does not belong to the programs we start; done here, because
// no other thread may be running when the environment changes.
static void take_variable(const char *name, char *out, size_t size) {
    const char *value = getenv(name);
    copy_text(out, size, value ? value : "");
    unsetenv(name);
}

bool desktop_start(const char *app_id, Err *err) {
    copy_text(desktop.app_id, sizeof desktop.app_id, app_id);
    take_variable("DESKTOP_STARTUP_ID", desktop.startup_id, sizeof desktop.startup_id);
    take_variable("XDG_ACTIVATION_TOKEN", desktop.activation_token, sizeof desktop.activation_token);
    wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (wake_fd < 0) return fail(err, "eventfd failed");
    bool wayland = !str_empty(getenv("WAYLAND_DISPLAY")), x = !str_empty(getenv("DISPLAY"));
    desktop.wayland = wayland && wl_start(err);
    if (!desktop.wayland && ((wayland && !x) || !x_start(err))) {
        desktop_stop();
        return false;
    }
    watch_signals();
    bus_start();
    return true;
}

void desktop_stop(void) {
    bus_stop();
    if (desktop.wayland) wl_stop();
    x_stop();
    if (wake_fd >= 0) close(wake_fd);
    wake_fd = -1;
    desktop = (Desktop){.x = {.fd = -1, .dead = true}};
    queue.count = 0;
}

bool desktop_prefers_dark(void) { return portal_prefers_dark(desktop.settings.dark); }
bool desktop_prefers_subpixel(void) { return desktop.settings.subpixel; }
