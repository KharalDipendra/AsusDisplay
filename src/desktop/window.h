// The connection to the desktop, the app's window, and the events that tell the app about both.
// Linux speaks the Wayland or the X11 protocol straight over the display server's socket, and D-Bus
// for dialogs and the tray. Windows uses Win32. All of it belongs to the main thread, except
// desktop_wake(), and so do the headers next to this one: clipboard.h, shortcuts.h, file_dialog.h,
// links.h, tray.h and overlay.h.
#pragma once
#include "base/error.h"
#include "base/keys.h"
#include "draw/pixels.h" // places are in physical pixels, from the window's top left

// ---- events

typedef enum {
    // Timed out, or only woken by desktop_wake().
    EV_NONE,
    // The window's close button, Alt+F4 or the taskbar.
    EV_CLOSE,
    // The first event after window_open() is one of these: draw everything and present it.
    EV_RESIZE,
    EV_MOUSE_MOVE,
    EV_MOUSE_LEAVE,
    EV_MOUSE_DOWN,
    EV_MOUSE_UP,
    // Fractions of a line come from touchpads.
    EV_WHEEL,
    EV_KEY_DOWN,
    // Text typed, after the keyboard layout and dead keys.
    EV_TEXT,
    EV_FOCUS,
    EV_BLUR,
    // See window_is_maximized().
    EV_STATE,
    // The system switched between light and dark.
    EV_THEME,
    // See shortcuts.h.
    EV_SHORTCUT,
    // Left click on the tray icon.
    EV_TRAY_CLICK,
    // An item was chosen in the tray menu.
    EV_TRAY_MENU,
    // The wheel over the tray icon. Linux only.
    EV_TRAY_SCROLL,
    // A monitor was plugged in or removed.
    EV_DISPLAYS,
    // See file_dialog.h.
    EV_DIALOG,
    // The computer is back from sleep.
    EV_RESUME,
    // The session is ending.
    EV_QUIT,
} DesktopEventKind;

enum { MOUSE_LEFT = 1, MOUSE_MIDDLE, MOUSE_RIGHT, MOUSE_BACK, MOUSE_FORWARD };

// clang-format off
typedef struct {
    DesktopEventKind kind;  // says which member below counts; the kinds without one have none
    union {
        struct { int width, height; float scale; } resize;  // EV_RESIZE
        struct { int x, y, button, clicks; } mouse;         // EV_MOUSE_MOVE, _DOWN, _UP; clicks: 2 = double click
        struct { float dx, dy; u8 mods; } wheel;            // EV_WHEEL, in lines; up and right are positive
        struct { int code; u8 mods; bool repeat; } key;     // EV_KEY_DOWN; code: KeyCode; repeat: again, since it is held down
        char text[32];                                      // EV_TEXT
        int shortcut;                                       // EV_SHORTCUT: the id given to shortcut_register()
        int tray_item;                                      // EV_TRAY_MENU
        int tray_steps;                                     // EV_TRAY_SCROLL: 1 or -1
    };
} DesktopEvent;
// clang-format on

// ---- the connection to the desktop

// `app_id` is also the class of the window, by which the desktop finds the menu entry.
bool desktop_start(const char *app_id, Err *err);
void desktop_stop(void);
// Waits up to `timeout_ms`, -1 for ever. False when the display server is gone.
bool desktop_next_event(DesktopEvent *out, int timeout_ms);
// From any thread: makes desktop_next_event() return.
void desktop_wake(void);
bool desktop_prefers_dark(void);
// Whether the system wants text with coloured edges.
bool desktop_prefers_subpixel(void);

// ---- the window

typedef enum {
    CURSOR_ARROW,
    CURSOR_HAND,
    CURSOR_TEXT,
    CURSOR_RESIZE_H,
    CURSOR_RESIZE_V,
    CURSOR_RESIZE_NWSE,
    CURSOR_RESIZE_NESW,
    CURSOR_COUNT
} Cursor;
typedef enum {
    EDGE_NONE,
    EDGE_TOP,
    EDGE_BOTTOM,
    EDGE_LEFT,
    EDGE_RIGHT,
    EDGE_TOP_LEFT,
    EDGE_TOP_RIGHT,
    EDGE_BOTTOM_LEFT,
    EDGE_BOTTOM_RIGHT
} Edge;

// The program draws its own title bar, so the window has no system frame. Sizes here are in points:
// pixels = points * scale.
typedef struct {
    const char *title;
    int width, height, min_width, min_height;
} WindowOptions;

// There is one window at a time, and all of these are about it: it has to be open.
bool window_open(const WindowOptions *o, Err *err);
// Nothing happens when it isn't open.
void window_close(void);
// 1.0 at 96 DPI.
float window_scale(void);
// In pixels.
void window_size(int *width, int *height);
bool window_is_maximized(void);
// Also restores it and brings it to the front.
void window_show(void);
void window_minimize(void);
void window_toggle_maximize(void);

// Both hand a drag to the system while the button is down, and EV_MOUSE_UP follows at once. Start a
// move on the first EV_MOUSE_MOVE after the press, not on the press itself: otherwise the system
// swallows the second click of a double click. Resizing can start on the press.
void window_start_move(void);
void window_start_resize(Edge edge);

void window_set_cursor(Cursor c);
// Where the app draws its maximize button, so that Windows 11 shows its snap layouts there.
void window_set_maximize_button(Rect r);
// Icons are 0xAARRGGBB, not premultiplied.
void window_set_icon(const u32 *argb, int width, int height);
// The HWND on Windows, the window's number under X11, NULL under Wayland.
void *window_native(void);

// The picture: 0xFFRRGGBB, `stride` pixels to a row, valid until the next EV_RESIZE. Shared with
// the display server where possible, so drawing goes straight into the memory it reads. Ask for it
// before drawing each frame: that waits until the last one has been read.
u32 *window_pixels(int *stride);
void window_present(const Rect *changed, size_t count);
void window_present_all(void);
