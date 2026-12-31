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
// window.h uses two of Windows' names for keys, with other values. shortcuts.c needs those of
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
    int width, height; // of the bitmap, which has room for the window's size or more
    bool drawn;        // it holds something to show
} Picture;

typedef struct {
    int x, y;             // where the app was told last that it is
    int press_x, press_y; // where a button went down last
    bool inside;          // EV_MOUSE_LEAVE is still to come
} Mouse;

typedef struct {
    Arena arena;
    const u32 *argb; // the app's picture, from which both are made again for each DPI. NULL: none
    int width, height;
    HICON taskbar, title_bar;
} WindowIcon;

struct Window {
    HWND hwnd; // NULL while no window is open

    // The main thread's: what the app draws for, and whether its first picture is yet to come.
    int width, height;
    float scale;
    bool show_when_drawn;

    // The window thread's.
    int min_width, min_height; // points
    int dpi;
    Mouse mouse;
    wchar_t high_surrogate; // the first half of a character that comes in two messages
    WindowIcon icon;

    // For both.
    Picture picture;
    atomic_int cursor; // Cursor
    Mutex lock;        // for all below
    WindowState state;
    int client_width, client_height; // the size that Windows gave us; the app follows
    Rect maximize_button;
};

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
enum { WM_BEGIN_DRAG = WM_APP + 1, WM_CHANGE_CURSOR }; // what the main thread posts to the window
bool window_register_class(Err *err);                  // before the window thread starts

// window_state.c
void window_size_changed(Window *w); // looks whether it has, and gives the app a moment to follow
void window_state_changed(Window *w);
void window_focus_changed(Window *w, bool focused);
void window_take_size(Window *w, int width, int height, float scale); // main: on EV_RESIZE

// window_frame.c
SIZE frame_outer_size(int width, int height, int dpi); // of a window with this client area
bool frame_message(Window *w, const MSG *m, LRESULT *answer);
void frame_follow_theme(const Window *w);

// picture.c
void picture_fit(Picture *p, int width, int height); // main
void picture_free(Picture *p);                       // main
void picture_paint(Window *w);
HBITMAP bitmap_of_pixels(HDC dc, int width, int height, u32 **pixels); // NULL when it fails

// icon.c
HICON icon_from_picture(const u32 *argb, int width, int height, int size); // NULL when it fails
void window_icon_make(Window *w, UINT dpi);
void window_icon_free(WindowIcon *icon);

// keyboard.c
bool keyboard_message(Window *w, const MSG *m);
u8 mods_now(void);
int key_to_virtual(int key); // 0 when no key types it. Any thread

// mouse.c
bool mouse_message(Window *w, const MSG *m, LRESULT *answer);
