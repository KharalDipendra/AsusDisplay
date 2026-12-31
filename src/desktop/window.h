// The app's window and what the desktop hands to it: input, clipboard, cursors, global shortcuts
// and file dialogs. Linux speaks the Wayland or the X11 protocol straight over the display server's
// socket, and D-Bus for dialogs and the tray. Windows uses Win32. All of it belongs to the main
// thread, except desktop_wake().
#pragma once
#include "base/arena.h"
#include "base/error.h"

// Physical pixels, from the window's top left.
typedef struct {
    int x, y, w, h;
} Rect;
typedef struct Window Window;

// ---- events

typedef enum {
    // Timed out, or only woken by desktop_wake().
    EV_NONE,
    // The window's close button, Alt+F4 or the taskbar.
    EV_CLOSE,
    // The first event after window_open() is one of these: draw everything and present it.
    EV_RESIZE,
    // The system lost some of the picture: present everything again. Rare, because what we still
    // have is shown again unasked.
    EV_PAINT,
    EV_MOUSE_MOVE,
    EV_MOUSE_LEAVE,
    EV_MOUSE_DOWN,
    EV_MOUSE_UP,
    // Fractions of a line come from touchpads.
    EV_WHEEL,
    EV_KEY_DOWN,
    EV_KEY_UP,
    // Text typed, after the keyboard layout and dead keys.
    EV_TEXT,
    EV_FOCUS,
    EV_BLUR,
    // Maximized, minimized or shown changed: see window_state().
    EV_STATE,
    // The system switched between light and dark.
    EV_THEME,
    // A shortcut of hotkey_register(). It comes again while held down: always on Linux, on Windows
    // with SHORTCUT_REPEATS.
    EV_HOTKEY,
    // Left click on the tray icon.
    EV_TRAY_CLICK,
    // An item was chosen in the tray menu.
    EV_TRAY_MENU,
    // The wheel over the tray icon. Linux only.
    EV_TRAY_SCROLL,
    // A monitor was plugged in or removed.
    EV_DISPLAYS,
    // The file dialog is closed: see dialog_path().
    EV_DIALOG,
    EV_SLEEP,
    EV_RESUME,
    // The session is ending.
    EV_QUIT,
} DesktopEventKind;

// Letters, digits and punctuation are their unshifted ASCII code, letters in upper case. The rest
// start above ASCII.
typedef enum {
    KEY_NONE = 0,
    KEY_SPACE = ' ',
    KEY_ENTER = 256,
    KEY_ESCAPE,
    KEY_TAB,
    KEY_BACKSPACE,
    KEY_DELETE,
    KEY_INSERT,
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_F1,
    KEY_F2,
    KEY_F3,
    KEY_F4,
    KEY_F5,
    KEY_F6,
    KEY_F7,
    KEY_F8,
    KEY_F9,
    KEY_F10,
    KEY_F11,
    KEY_F12,
} KeyCode;
enum { MOD_CTRL = 1, MOD_ALT = 2, MOD_SHIFT = 4, MOD_SUPER = 8 };
enum { MOUSE_LEFT = 1, MOUSE_MIDDLE, MOUSE_RIGHT, MOUSE_BACK, MOUSE_FORWARD };

// clang-format off
typedef struct {
    DesktopEventKind kind;  // says which member below counts; the kinds without one have none
    union {
        struct { int width, height; float scale; } resize;  // EV_RESIZE
        struct { int x, y, button, clicks; } mouse;         // EV_MOUSE_MOVE, _DOWN, _UP; clicks: 2 = double click
        struct { int x, y; float dx, dy; u8 mods; } wheel;  // EV_WHEEL, in lines; up and right are positive
        struct { int code; u8 mods; bool repeat; } key;     // EV_KEY_DOWN, EV_KEY_UP; code: KeyCode
        char text[32];                                      // EV_TEXT
        int shortcut;                                       // EV_HOTKEY: the id given to hotkey_register()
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

typedef struct {
    bool visible, maximized, minimized, focused;
} WindowState;
typedef enum {
    CURSOR_ARROW,
    CURSOR_HAND,
    CURSOR_TEXT,
    CURSOR_RESIZE_H,
    CURSOR_RESIZE_V,
    CURSOR_RESIZE_NWSE,
    CURSOR_RESIZE_NESW,
    CURSOR_MOVE,
    CURSOR_FORBIDDEN,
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
    bool hidden;
} WindowOptions;

// There is one window at a time.
Window *window_open(const WindowOptions *o, Err *err);
void window_close(Window *w);
// 1.0 at 96 DPI.
float window_scale(const Window *w);
// In pixels.
void window_size(const Window *w, int *width, int *height);
WindowState window_state(const Window *w);
// Also restores it and brings it to the front.
void window_show(Window *w);
void window_hide(Window *w);
void window_minimize(Window *w);
void window_toggle_maximize(Window *w);

// Both hand a drag to the system while the button is down, and EV_MOUSE_UP follows at once. Start a
// move on the first EV_MOUSE_MOVE after the press, not on the press itself: otherwise the system
// swallows the second click of a double click. Resizing can start on the press.
void window_start_move(Window *w);
void window_start_resize(Window *w, Edge edge);

void window_set_cursor(Window *w, Cursor c);
// Where the app draws its maximize button, so that Windows 11 shows its snap layouts there.
void window_set_maximize_button(Window *w, Rect r);
// Icons are 0xAARRGGBB, not premultiplied.
void window_set_icon(Window *w, const u32 *argb, int width, int height);
// The HWND on Windows, the window's number under X11, NULL under Wayland.
void *window_native(const Window *w);

// The picture: 0xFFRRGGBB, `stride` pixels to a row, valid until the next EV_RESIZE. Shared with
// the display server where possible, so drawing goes straight into the memory it reads. Ask for it
// before drawing each frame: that waits until the last one has been read.
u32 *window_pixels(Window *w, int *stride);
// A count of 0 means all of it.
void window_present(Window *w, const Rect *changed, size_t count);

// ---- clipboard and shortcuts

// NULL when it holds no text.
char *clipboard_get(Arena *a);
void clipboard_set(const char *text);

// To be added to the MOD_ values: the shortcut comes again while it is held down.
enum { SHORTCUT_REPEATS = 16 };
// A shortcut that works whichever window has the keyboard. `id` comes back with EV_HOTKEY.
bool hotkey_register(int id, u8 mods, int key, Err *err);
void hotkey_unregister(int id);

// ---- file dialogs and links

// The app goes on while the system's file dialog is open. EV_DIALOG tells that the person is done
// with it.
typedef enum { DIALOG_OPEN_FILE, DIALOG_SAVE_FILE, DIALOG_OPEN_FOLDER } DialogKind;
typedef struct {
    DialogKind kind;
    const char *title;
    // To suggest for a new file, or NULL.
    const char *name;
    // The only extension to show, without the dot, or NULL.
    const char *filter;
} DialogOptions;
// False, and nothing happens, while another one is open.
bool dialog_open(const DialogOptions *o);
// What was chosen, until the next dialog_open(). NULL when it was cancelled.
const char *dialog_path(void);
bool open_url(const char *url);
