// The one place that chooses between X11 and Wayland. Which of them it is depends on how the person
// logged in: display_start() finds out, and every call that depends on it goes through here.
#include "desktop_linux.h"
#include "base/error.h"
#include "base/text.h"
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

// The X server repeats keys itself.
int display_next_repeat(void) {
    return on_wayland() ? wayland_next_repeat() : -1;
}

void display_repeat_key(void) {
    if (on_wayland()) wayland_repeat_key();
}

// ---- the window

static bool open_window(Window *w, bool shown, Err *err) {
    return on_wayland() ? wayland_window_open(w, shown, err) : x11_window_open(w, err);
}

Window *window_open(const WindowOptions *o, Err *err) {
    Window *w = &desktop.window;
    if (w->open) return fail(err, "The window is already open"), NULL;
    if (display_gone()) return fail(err, "The display server is gone"), NULL;
    *w = (Window){.want_width = o->width,
                  .want_height = o->height,
                  .min_width = o->min_width,
                  .min_height = o->min_height,
                  .cursor = CURSOR_COUNT};
    copy_text(w->title, sizeof w->title, o->title);
    if (!open_window(w, !o->hidden, err)) return NULL;
    w->open = true;
    window_set_cursor(w, CURSOR_ARROW);
    if (!o->hidden) window_show(w);
    return w;
}

void window_close(Window *w) {
    if (!w || !w->open) return;
    if (on_wayland())
        wayland_window_close();
    else
        x11_window_close();
    *w = (Window){0};
}

void window_show(Window *w) {
    if (on_wayland())
        wayland_window_show(w);
    else
        x11_window_show(w);
}

void window_hide(Window *w) {
    if (on_wayland())
        wayland_window_hide(w);
    else
        x11_window_hide(w);
}

void window_minimize(Window *w) {
    (void)w;
    if (on_wayland())
        wayland_window_minimize();
    else
        x11_window_minimize();
}

void window_toggle_maximize(Window *w) {
    if (on_wayland())
        wayland_window_toggle_maximize(w);
    else
        x11_window_toggle_maximize();
}

void window_start_move(Window *w) {
    (void)w;
    if (on_wayland())
        wayland_window_start_move();
    else
        x11_window_start_move();
}

void window_start_resize(Window *w, Edge edge) {
    (void)w;
    if (on_wayland())
        wayland_window_start_resize(edge);
    else
        x11_window_start_resize(edge);
}

void window_set_cursor(Window *w, Cursor c) {
    if (w->cursor == c) return;
    w->cursor = c;
    if (on_wayland())
        wayland_show_cursor();
    else
        x11_window_set_cursor(c);
}

// Under Wayland the desktop takes the icon from the menu entry that is named after the app.
void window_set_icon(Window *w, const u32 *argb, int width, int height) {
    (void)w;
    if (!on_wayland()) x11_window_set_icon(argb, width, height);
}

void *window_native(const Window *w) {
    (void)w;
    return on_wayland() ? NULL : (void *)(uintptr_t)x11_window_id();
}

// ---- the picture

void display_apply_size(int width, int height) {
    if (on_wayland())
        wayland_window_apply_size(&desktop.window, width, height);
    else
        x11_window_apply_size(&desktop.window, width, height);
}

u32 *window_pixels(Window *w, int *stride) {
    return on_wayland() ? wayland_window_pixels(w, stride) : x11_window_pixels(w, stride);
}

void window_present(Window *w, const Rect *changed, size_t count) {
    (void)w;
    if (on_wayland())
        wayland_window_present(changed, count);
    else
        x11_window_present(changed, count);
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
bool hotkey_register(int id, u8 mods, int key, Err *err) {
    if (on_wayland() && x11_gone() && !x11_start(X11_FOR_SHORTCUTS, err)) return false;
    return x11_shortcut_register(id, mods & ~SHORTCUT_REPEATS, key, err);
}

void hotkey_unregister(int id) {
    x11_shortcut_unregister(id);
}

// ---- the same for both

float window_scale(const Window *w) {
    return w->scale;
}

void window_size(const Window *w, int *width, int *height) {
    *width = w->width;
    *height = w->height;
}

WindowState window_state(const Window *w) {
    return (WindowState){w->visible, w->maximized, w->minimized, w->focused};
}

// Only Windows shows its snap layouts there.
void window_set_maximize_button(Window *w, Rect r) {
    (void)w;
    (void)r;
}
