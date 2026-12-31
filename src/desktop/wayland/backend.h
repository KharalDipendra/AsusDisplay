// What display_linux.c calls when the display is a Wayland compositor. `w` is desktop.window.
#pragma once
#include "base/arena.h"
#include "base/error.h"
#include "../desktop_linux.h"

// ---- wayland.c and connection.c

// False when there is no compositor or it lacks something we need.
bool wayland_start(Err *err);
void wayland_stop(void);
bool wayland_gone(void);
int wayland_socket(void);
void wayland_flush(void);
// False when nothing had arrived.
bool wayland_handle_events(void);

// ---- window.c and picture.c

bool wayland_window_open(Window *w, bool shown, Err *err);
void wayland_window_close(void);
void wayland_window_show(Window *w);
void wayland_window_hide(Window *w);
void wayland_window_minimize(void);
void wayland_window_toggle_maximize(const Window *w);
void wayland_window_start_move(void);
void wayland_window_start_resize(Edge edge);
void wayland_window_apply_size(Window *w, int width, int height);
u32 *wayland_window_pixels(Window *w, int *stride);
void wayland_window_present(const Rect *changed, size_t count);

// ---- keyboard.c, cursor.c and clipboard.c

// Milliseconds until a held key repeats, -1 when none is held.
int wayland_next_repeat(void);
// Repeats it if it is time.
void wayland_repeat_key(void);
// Shows the window's cursor if the pointer is over it.
void wayland_show_cursor(void);
char *wayland_clipboard_get(Arena *a);
void wayland_clipboard_set(const char *text);
