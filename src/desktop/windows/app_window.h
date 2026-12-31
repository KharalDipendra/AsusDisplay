// The app's window: all that is kept for it, and what the files about it ask of each other. The
// functions for the app are in desktop/window.h.
//
// Window procedures get their Window from the window itself (GWLP_USERDATA). window_thread.c tells
// which thread does what.
#pragma once
#include "base/arena.h"
#include "base/error.h"
#include "base/thread.h"
#include "desktop/window.h"
#include <stdatomic.h>
#include <windows.h>
#include <windowsx.h>
// base/keys.h uses two of Windows' names for keys, with other values. shortcuts.c needs those of
// Windows.
enum { HOTKEY_ALT = MOD_ALT, HOTKEY_SHIFT = MOD_SHIFT };
#undef MOD_ALT
#undef MOD_SHIFT

// What the app draws in. The app's thread fills it, and either thread copies it to the screen.
typedef struct {
    Mutex lock;
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ old_bitmap;
    u32 *pixels;
    // Of the bitmap, which has room for the window's size or more.
    int width, height;
    // It holds something to show.
    bool drawn;
} Picture;

typedef struct {
    // Where the app was told last that it is.
    int x, y;
    // Where a button went down last.
    int press_x, press_y;
    // EV_MOUSE_LEAVE is still to come.
    bool inside;
} Mouse;

typedef struct {
    Arena arena;
    // The app's picture, from which both are made again for each DPI. NULL: none.
    const u32 *argb;
    int width, height;
    HICON taskbar, title_bar;
} WindowIcon;

typedef struct {
    // NULL while no window is open.
    HWND hwnd;

    // The main thread's: what the app draws for, and whether its first picture is yet to come.
    int width, height;
    float scale;
    bool show_when_drawn;

    // The window thread's.
    // Points.
    int min_width, min_height;
    int dpi;
    Mouse mouse;
    // The first half of a character that comes in two messages.
    wchar_t high_surrogate;
    WindowIcon icon;

    // For both.
    Picture picture;
    // A Cursor.
    atomic_int cursor;
    atomic_bool maximized;
    // For all below.
    Mutex lock;
    // The size that Windows gave us; the app follows.
    int client_width, client_height;
    Rect maximize_button;
} Window;

// The program's own icon, for as long as the app has not given one.
#define PROGRAM_ICON MAKEINTRESOURCEW(1)

static inline float scale_of(int dpi) {
    return (float)dpi / USER_DEFAULT_SCREEN_DPI;
}
static inline int in_pixels(int points, int dpi) {
    return MulDiv(points, dpi, USER_DEFAULT_SCREEN_DPI);
}

// Every function below runs on the window thread, except where it says otherwise. Those that
// take a message return true when they have dealt with it, with `answer` as the result.

// window.c
// What the main thread posts to the window.
enum { WM_BEGIN_DRAG = WM_APP + 1, WM_CHANGE_CURSOR };
// Before the window thread starts.
bool window_register_class(Err *err);

// window_state.c
// Looks whether it has, and gives the app a moment to follow.
void window_size_changed(Window *w);
void window_state_changed(Window *w);
// On the main thread, when the app takes EV_RESIZE.
void window_take_size(Window *w, int width, int height, float scale);

// window_frame.c
// Of a window with this client area.
SIZE frame_outer_size(int width, int height, int dpi);
bool frame_message(Window *w, const MSG *m, LRESULT *answer);
void frame_follow_theme(const Window *w);

// picture.c
// These two on the main thread.
void picture_fit(Picture *p, int width, int height);
void picture_free(Picture *p);
void picture_paint(Window *w);
// NULL when it fails.
HBITMAP bitmap_of_pixels(HDC dc, int width, int height, u32 **pixels);

// icon.c
// NULL when it fails.
HICON icon_from_picture(const u32 *argb, int width, int height, int size);
void window_icon_make(Window *w, UINT dpi);
void window_icon_free(WindowIcon *icon);

// keyboard.c
bool keyboard_message(Window *w, const MSG *m);
u8 mods_now(void);
// 0 when no key types it. Any thread.
int key_to_virtual(int key);

// mouse.c
bool mouse_message(Window *w, const MSG *m, LRESULT *answer);
