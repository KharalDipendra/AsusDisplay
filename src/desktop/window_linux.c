// The window for the app: every call goes to Wayland or to X11, whichever the program found when it
// started.
#include "desktop_linux.h"
#include "base/error.h"
#include "base/text.h"

struct Window the_window;

Window *window_open(const WindowOptions *o, Err *err) {
    Window *w = &the_window;
    if (w->open) return fail(err, "The window is already open"), NULL;
    if (display_gone()) return fail(err, "The display server is gone"), NULL;
    *w = (Window){.want_width = o->width,
                  .want_height = o->height,
                  .min_width = o->min_width,
                  .min_height = o->min_height,
                  .cursor = CURSOR_COUNT};
    copy_text(w->title, sizeof w->title, o->title);
    if (!(desktop.wayland ? wl_window_open(w, !o->hidden, err) : x_window_open(w, err)))
        return NULL;
    w->open = true;
    window_set_cursor(w, CURSOR_ARROW);
    if (!o->hidden) window_show(w);
    return w;
}

void window_close(Window *w) {
    if (!w || !w->open) return;
    if (desktop.wayland)
        wl_window_close();
    else
        x_window_close(w);
    *w = (Window){0};
}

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
void *window_native(const Window *w) {
    return (void *)(uintptr_t)w->id;
}

void window_show(Window *w) {
    desktop.wayland ? wl_window_show(w) : x_window_show(w);
}
void window_hide(Window *w) {
    desktop.wayland ? wl_window_hide(w) : x_window_hide(w);
}
void window_minimize(Window *w) {
    desktop.wayland ? wl_window_minimize() : x_window_minimize(w);
}
void window_toggle_maximize(Window *w) {
    desktop.wayland ? wl_window_toggle_maximize(w) : x_window_toggle_maximize(w);
}
void window_start_move(Window *w) {
    desktop.wayland ? wl_window_start_move() : x_window_start_move(w);
}
void window_start_resize(Window *w, Edge edge) {
    desktop.wayland ? wl_window_start_resize(edge) : x_window_start_resize(w, edge);
}
void window_apply_size(int width, int height) {
    desktop.wayland ? wl_window_apply_size(width, height) : x_window_apply_size(width, height);
}

void window_set_cursor(Window *w, Cursor c) {
    if (w->cursor == c) return;
    w->cursor = c;
    if (desktop.wayland)
        wl_show_cursor();
    else
        x_window_set_cursor(w, c);
}
void window_set_icon(Window *w, const u32 *argb, int width, int height) {
    if (!desktop.wayland)
        x_window_set_icon(w, argb, width,
                          height); // Wayland takes it from the menu entry named after the app
}
void window_set_maximize_button(Window *w, Rect r) {
    (void)w;
    (void)r;
}

u32 *window_pixels(Window *w, int *stride) {
    return desktop.wayland ? wl_window_pixels(stride) : x_window_pixels(w, stride);
}
void window_present(Window *w, const Rect *changed, size_t count) {
    if (desktop.wayland)
        wl_window_present(changed, count);
    else
        x_window_present(w, changed, count);
}

// ---- clipboard and shortcuts

char *clipboard_get(Arena *a) {
    return desktop.wayland ? wl_clipboard_get(a) : x_clipboard_get(a);
}
void clipboard_set(const char *text) {
    desktop.wayland ? wl_clipboard_set(text) : x_clipboard_set(text);
}

// Wayland itself has no global shortcuts. The X server that most Wayland desktops also run takes
// them, though many desktops only let it see the keyboard while an X11 program is in front.
bool hotkey_register(int id, u8 mods, int key, Err *err) {
    if (desktop.wayland && desktop.x.dead && !x_start(err)) return false;
    return x_shortcut_register(id, mods & ~SHORTCUT_REPEATS, key, err);
}
void hotkey_unregister(int id) {
    x_shortcut_unregister(id);
}
