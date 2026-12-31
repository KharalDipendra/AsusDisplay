// Start-up and the loop. Everything that can happen arrives on a descriptor: the display server's
// socket, the message buses, and one that desktop_wake() writes to. One poll() waits for them all.
#include "desktop_linux.h"
#include "base/clock.h"
#include "base/error.h"
#include "base/text.h"
#include "dbus/session.h"
#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

Desktop desktop;

// ---- events for the app

void push_event(DesktopEvent e) {
    queue_push(&desktop.events, e);
}

bool event_waiting(DesktopEventKind kind) {
    return queue_have(&desktop.events, kind);
}

// The window takes on a new size when the app hears of it, not earlier: until then the app draws in
// the old one.
static bool pop_event(DesktopEvent *out) {
    if (!queue_pop(&desktop.events, out)) return false;
    if (out->kind == EV_RESIZE) display_apply_size(out->resize.width, out->resize.height);
    return true;
}

// ---- the loop

static void take_wake_up(void) {
    u64 count;
    if (read(desktop.wake_fd, &count, sizeof count) != sizeof count) return;
    file_dialog_woken();
    if (desktop.asked_to_quit) {
        // A signal from here on wakes us once more.
        desktop.asked_to_quit = 0;
        push_event((DesktopEvent){.kind = EV_QUIT});
    } else {
        desktop.woken = true;
    }
}

// Waits until one of our descriptors has something to read. Like poll().
static int wait_for_input(int timeout_ms, bool *woken) {
    enum { WAKE, DISPLAYS, BUSES = DISPLAYS + DISPLAY_SOCKETS, ALL = BUSES + BUS_SOCKETS };
    int display[DISPLAY_SOCKETS], bus[BUS_SOCKETS];
    display_sockets(display);
    buses_sockets(bus);
    // poll() passes over descriptors of -1.
    struct pollfd fds[ALL] = {[WAKE] = {.fd = desktop.wake_fd, .events = POLLIN}};
    for (int i = 0; i < DISPLAY_SOCKETS; i++)
        fds[DISPLAYS + i] = (struct pollfd){.fd = display[i], .events = POLLIN};
    for (int i = 0; i < BUS_SOCKETS; i++)
        fds[BUSES + i] = (struct pollfd){.fd = bus[i], .events = POLLIN};
    int ready = poll(fds, ALL, timeout_ms);
    *woken = ready > 0 && fds[WAKE].revents;
    return ready;
}

// Waits for something and handles it. False when nothing came.
static bool pump_events(int timeout_ms) {
    if (display_gone()) return false;
    if (display_handle_events()) return true;
    buses_read();
    if (desktop.events.count) return true;

    display_flush();
    int timer = display_next_timer();
    bool timer_first = timer >= 0 && (timeout_ms < 0 || timer < timeout_ms);
    bool woken;
    int ready = wait_for_input(timer_first ? timer : timeout_ms, &woken);
    if (ready < 0 && errno == EINTR) return true;
    if (timer >= 0) display_run_timers();
    if (ready <= 0) return timer_first;

    if (woken) take_wake_up();
    display_handle_events();
    buses_read();
    return true;
}

bool desktop_next_event(DesktopEvent *out, int timeout_ms) {
    u64 start = now_ms();
    int left = timeout_ms;
    for (;;) {
        if (pop_event(out)) return true;
        if (display_gone()) return false;
        bool timed_out = !desktop.woken && !pump_events(left) && !display_gone();
        if (timed_out || (desktop.woken && !desktop.events.count)) {
            desktop.woken = false;
            *out = (DesktopEvent){.kind = EV_NONE};
            return true;
        }
        if (timeout_ms >= 0) left = (int)MAX((i64)(start + (u64)timeout_ms) - (i64)now_ms(), 0);
    }
}

void desktop_wake(void) {
    if (!desktop.can_wake) return;
    u64 one = 1;
    // Full means that it is set already.
    if (write(desktop.wake_fd, &one, sizeof one) < 0) return;
}

// ---- start and stop

static void on_quit_signal(int number) {
    (void)number;
    int saved = errno;
    desktop.asked_to_quit = 1;
    desktop_wake();
    errno = saved;
}

// The first request to end becomes EV_QUIT; a second one ends the program at once.
static void watch_signals(void) {
    static const int SIGNALS[] = {SIGTERM, SIGINT, SIGHUP};
    for (size_t i = 0; i < COUNT(SIGNALS); i++) {
        struct sigaction old;
        struct sigaction action = {.sa_handler = on_quit_signal,
                                   .sa_flags = (int)SA_RESETHAND | SA_RESTART};
        // Whoever started us may want a signal ignored, as nohup does.
        if (sigaction(SIGNALS[i], NULL, &old) == 0 && old.sa_handler == SIG_DFL)
            sigaction(SIGNALS[i], &action, NULL);
    }
}

// What the menu that started us passed on. Taken out, because it does not belong to the programs we
// start; done here, because no other thread may be running when the environment changes.
static void take_variable(const char *name, char *out, size_t size) {
    const char *value = getenv(name);
    copy_text(out, size, value ? value : "");
    unsetenv(name);
}

bool desktop_start(const char *app_id, Err *err) {
    copy_text(desktop.app_id, sizeof desktop.app_id, app_id);
    take_variable("DESKTOP_STARTUP_ID", desktop.startup_id, sizeof desktop.startup_id);
    take_variable("XDG_ACTIVATION_TOKEN", desktop.activation_token,
                  sizeof desktop.activation_token);
    desktop.wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (desktop.wake_fd < 0) return fail(err, "eventfd failed");
    desktop.can_wake = true;
    if (!display_start(err)) {
        desktop_stop();
        return false;
    }
    watch_signals();
    buses_start();
    return true;
}

void desktop_stop(void) {
    buses_stop();
    display_stop();
    if (desktop.can_wake) close(desktop.wake_fd);
    memset(&desktop, 0, sizeof desktop);
}

bool desktop_prefers_dark(void) {
    return appearance_prefers_dark(desktop.settings.dark);
}

bool desktop_prefers_subpixel(void) {
    return desktop.settings.subpixel;
}
