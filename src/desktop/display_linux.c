// The one place that chooses between X11 and Wayland. Which of them it is depends on how the person
// logged in: display_start() finds out, and every call that depends on it goes through here.
#include "desktop_linux.h"
#include "base/clock.h"
#include "base/error.h"
#include "base/text.h"
#include "clipboard.h"
#include "shortcuts.h"
#include "wayland/backend.h"
#include "x11/backend.h"
#include <stdlib.h>

static bool on_wayland(void) {
    return desktop.display == DISPLAY_WAYLAND;
}

// ---- start and stop

bool display_start(Err *err) {
    bool has_wayland = !str_empty(getenv("WAYLAND_DISPLAY"));
    bool has_x11 = !str_empty(getenv("DISPLAY"));
    if (has_wayland && wayland_start(err)) {
        desktop.display = DISPLAY_WAYLAND;
        return true;
    }
    // Then what went wrong with Wayland is the better thing to report.
    if (has_wayland && !has_x11) return false;
    if (!x11_start(X11_FOR_EVERYTHING, err)) return false;
    desktop.display = DISPLAY_X11;
    return true;
}

void display_stop(void) {
    if (on_wayland()) wayland_stop();
    x11_stop();
    desktop.display = DISPLAY_NONE;
}

// ---- for the loop
// Under Wayland the X11 side may run as well, for shortcuts.

bool display_gone(void) {
    return on_wayland() ? wayland_gone() : x11_gone();
}

void display_flush(void) {
    if (on_wayland()) wayland_flush();
    x11_flush();
}

bool display_handle_events(void) {
    bool any = on_wayland() && wayland_handle_events();
    return x11_handle_events() || any;
}

void display_sockets(int fds[DISPLAY_SOCKETS]) {
    fds[0] = on_wayland() ? wayland_socket() : -1;
    fds[1] = x11_socket();
}

// When the X server has ended that takes our shortcuts, the compositor may start another one. One
// that ends again soon gets longer and longer pauses, and at last we leave it alone.
static int next_x11_try(void) {
    enum { FIRST_PAUSE_MS = 1000, LONGEST_PAUSE_MS = 32000, LONG_LIFE_MS = 60000 };
    typeof(desktop.x11_again) *again = &desktop.x11_again;
    if (!x11_gone() || !x11_has_shortcuts()) return -1;
    u64 now = now_ms();
    if (!again->due) {
        bool lived_long = !again->pause_ms
                          || (again->started && now - again->started > LONG_LIFE_MS);
        if (lived_long) again->pause_ms = FIRST_PAUSE_MS;
        if (again->pause_ms > LONGEST_PAUSE_MS) return -1;
        again->due = now + (u64)again->pause_ms;
        again->pause_ms *= 2;
    }
    return (int)MAX((i64)again->due - (i64)now, 0);
}

static void try_x11_again(void) {
    if (next_x11_try() != 0) return;
    desktop.x11_again.due = 0;
    desktop.x11_again.started = x11_start(X11_FOR_SHORTCUTS, NULL) ? now_ms() : 0;
}

// The X server repeats keys itself.
int display_next_timer(void) {
    if (!on_wayland()) return -1;
    int repeat = wayland_next_repeat(), x11 = next_x11_try();
    if (repeat < 0 || x11 < 0) return MAX(repeat, x11);
    return MIN(repeat, x11);
}

void display_run_timers(void) {
    if (!on_wayland()) return;
    wayland_repeat_key();
    try_x11_again();
}

// ---- the window

bool window_open(const WindowOptions *o, Err *err) {
    Window *w = &desktop.window;
    if (w->open) return fail(err, "The window is already open");
    if (display_gone()) return fail(err, "The display server is gone");
    *w = (Window){.want_width = o->width,
                  .want_height = o->height,
                  .min_width = o->min_width,
                  .min_height = o->min_height,
                  .cursor = CURSOR_COUNT};
    copy_text(w->title, sizeof w->title, o->title);
    w->open = on_wayland() ? wayland_window_open(w, err) : x11_window_open(w, err);
    if (!w->open) return false;
    window_set_cursor(CURSOR_ARROW);
    window_show();
    return true;
}

void window_close(void) {
    if (!desktop.window.open) return;
    if (on_wayland())
        wayland_window_close();
    else
        x11_window_close();
    desktop.window = (Window){0};
}

void window_show(void) {
    if (on_wayland())
        wayland_window_show();
    else
        x11_window_show();
}

void window_minimize(void) {
    if (on_wayland())
        wayland_window_minimize();
    else
        x11_window_minimize();
}

void window_toggle_maximize(void) {
    if (on_wayland())
        wayland_window_toggle_maximize(&desktop.window);
    else
        x11_window_toggle_maximize();
}

void window_start_move(void) {
    if (on_wayland())
        wayland_window_start_move();
    else
        x11_window_start_move();
}

void window_start_resize(Edge edge) {
    if (on_wayland())
        wayland_window_start_resize(edge);
    else
        x11_window_start_resize(edge);
}

void window_set_cursor(Cursor c) {
    if (desktop.window.cursor == c) return;
    desktop.window.cursor = c;
    if (on_wayland())
        wayland_show_cursor();
    else
        x11_window_set_cursor(c);
}

// Under Wayland the desktop takes the icon from the menu entry that is named after the app.
void window_set_icon(const u32 *argb, int width, int height) {
    if (!on_wayland()) x11_window_set_icon(argb, width, height);
}

void *window_native(void) {
    return on_wayland() ? NULL : (void *)(uintptr_t)x11_window_id();
}

// ---- the picture

void display_apply_size(int width, int height) {
    if (on_wayland())
        wayland_window_apply_size(&desktop.window, width, height);
    else
        x11_window_apply_size(&desktop.window, width, height);
}

u32 *window_pixels(int *stride) {
    Window *w = &desktop.window;
    return on_wayland() ? wayland_window_pixels(w, stride) : x11_window_pixels(w, stride);
}

void window_present(const Rect *changed, size_t count) {
    if (on_wayland())
        wayland_window_present(changed, count);
    else
        x11_window_present(changed, count);
}

void window_present_all(void) {
    window_present(&(Rect){0, 0, desktop.window.width, desktop.window.height}, 1);
}

// ---- the clipboard

char *clipboard_get(Arena *a) {
    return on_wayland() ? wayland_clipboard_get(a) : x11_clipboard_get(a);
}

void clipboard_set(const char *text) {
    if (on_wayland())
        wayland_clipboard_set(text);
    else
        x11_clipboard_set(text);
}

// ---- shortcuts

// Wayland itself has no global shortcuts. The X server that most Wayland desktops also run takes
// them, though many desktops only let it see the keyboard while an X11 program is in front.
bool shortcut_register(int id, u8 mods, int key, Err *err) {
    if (on_wayland() && x11_gone() && !x11_start(X11_FOR_SHORTCUTS, err)) return false;
    return x11_shortcut_register(id, mods & ~(SHORTCUT_REPEATS | SHORTCUT_ONCE), key,
                                 mods & SHORTCUT_ONCE, err);
}

void shortcut_unregister(int id) {
    x11_shortcut_unregister(id);
}

// ---- the same for both

float window_scale(void) {
    return desktop.window.scale;
}

void window_size(int *width, int *height) {
    *width = desktop.window.width;
    *height = desktop.window.height;
}

bool window_is_maximized(void) {
    return desktop.window.maximized;
}

// Only Windows shows its snap layouts there.
void window_set_maximize_button(Rect r) {
    (void)r;
}
