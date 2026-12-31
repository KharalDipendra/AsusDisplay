// What display_linux.c calls when the display is an X server. `w` is desktop.window.
#pragma once
#include "base/arena.h"
#include "base/error.h"
#include "../desktop_linux.h"

// ---- x11.c

// Under Wayland the X server that runs beside it may still take our global shortcuts.
typedef enum { X11_FOR_EVERYTHING, X11_FOR_SHORTCUTS } X11Purpose;
// Under Wayland the server may have ended and come back: then this signs on again and takes the
// shortcuts that there were.
bool x11_start(X11Purpose purpose, Err *err);
void x11_stop(void);
bool x11_gone(void);
// -1 when there is no connection.
int x11_socket(void);
void x11_flush(void);
// False when nothing had arrived.
bool x11_handle_events(void);

// ---- window.c

bool x11_window_open(Window *w, Err *err);
void x11_window_close(void);
// The window's number at the server, 0 when it isn't open.
u32 x11_window_id(void);
void x11_window_show(void);
void x11_window_minimize(void);
void x11_window_toggle_maximize(void);
void x11_window_start_move(void);
void x11_window_start_resize(Edge edge);
void x11_window_set_cursor(Cursor c);
void x11_window_set_icon(const u32 *argb, int width, int height);
void x11_window_apply_size(Window *w, int width, int height);
u32 *x11_window_pixels(Window *w, int *stride);
void x11_window_present(const Rect *changed, size_t count);

// ---- clipboard.c and shortcuts.c

char *x11_clipboard_get(Arena *a);
void x11_clipboard_set(const char *text);
// `once`: not again while the keys are held down.
bool x11_shortcut_register(int id, u8 mods, int key, bool once, Err *err);
void x11_shortcut_unregister(int id);
bool x11_has_shortcuts(void);
