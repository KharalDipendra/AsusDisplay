// The app's window and everything else the desktop hands us: input, clipboard, cursors, tray icon, global shortcuts, dialogs.
// Linux speaks the Wayland or the X11 protocol straight over the display server's socket, and D-Bus for the tray and dialogs. Windows uses
// Win32.
// All of it belongs to the main thread, except desktop_wake().
#pragma once
#include "../base/base.h"

typedef struct { int x, y, w, h; } Rect;                     // physical pixels, from the window's top left
typedef struct Window Window;

typedef enum {
    EV_NONE,            // timed out, or only woken by desktop_wake()
    EV_CLOSE,           // the window's close button, Alt+F4 or the taskbar
    EV_RESIZE,          // w, h, scale
                        // The first event after window_open() is one of these: draw everything and present it
    EV_PAINT,           // the system lost some of the picture: present everything again. Rare: what we still have is shown again unasked
    EV_MOUSE_MOVE, EV_MOUSE_LEAVE,
    EV_MOUSE_DOWN,      // button, clicks (2 = double click)
    EV_MOUSE_UP,
    EV_WHEEL,           // dx, dy in lines; fractions come from touchpads. Up and right are positive
    EV_KEY_DOWN,        // key, mods, repeat
    EV_KEY_UP,
    EV_TEXT,            // text typed, after the keyboard layout and dead keys
    EV_FOCUS, EV_BLUR,
    EV_STATE,           // maximized, minimized or shown changed: see window_state()
    EV_THEME,           // the system switched between light and dark
    EV_HOTKEY,          // id from hotkey_register(); comes again while held down: always on Linux, on Windows with SHORTCUT_REPEATS
    EV_TRAY_CLICK,      // left click on the tray icon
    EV_TRAY_MENU,       // id: item chosen in the tray menu
    EV_TRAY_SCROLL,     // the wheel over the tray icon: dy is 1 or -1 (Linux only)
    EV_DISPLAYS,        // a monitor was plugged in or removed
    EV_DIALOG,          // the file dialog is closed: see dialog_path()
    EV_SLEEP, EV_RESUME,
    EV_QUIT,            // the session is ending
} EventKind;

// Letters, digits and punctuation are their unshifted ASCII code, letters in upper case. The rest start above ASCII.
typedef enum {
    KEY_NONE = 0, KEY_SPACE = ' ',
    KEY_ENTER = 256, KEY_ESCAPE, KEY_TAB, KEY_BACKSPACE, KEY_DELETE, KEY_INSERT, KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_HOME, KEY_END,
    KEY_PAGE_UP, KEY_PAGE_DOWN,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12,
} KeyCode;
enum { MOD_CTRL = 1, MOD_ALT = 2, MOD_SHIFT = 4, MOD_SUPER = 8 };
enum { SHORTCUT_REPEATS = 16 };                                // with the MOD_ values: the shortcut comes again while it is held down
enum { MOUSE_LEFT = 1, MOUSE_MIDDLE, MOUSE_RIGHT, MOUSE_BACK, MOUSE_FORWARD };

typedef struct {
    EventKind kind;
    int x, y, w, h;
    int button, clicks, id;
    int key;              // KeyCode
    u8 mods;
    bool repeat;
    float dx, dy, scale;
    char text[32];
} Event;

typedef struct { bool visible, maximized, minimized, focused; } WindowState;
typedef enum { CURSOR_ARROW, CURSOR_HAND, CURSOR_TEXT, CURSOR_RESIZE_H, CURSOR_RESIZE_V, CURSOR_RESIZE_NWSE, CURSOR_RESIZE_NESW, CURSOR_MOVE,
               CURSOR_FORBIDDEN, CURSOR_COUNT } Cursor;
typedef enum { EDGE_NONE, EDGE_TOP, EDGE_BOTTOM, EDGE_LEFT, EDGE_RIGHT, EDGE_TOP_LEFT, EDGE_TOP_RIGHT, EDGE_BOTTOM_LEFT, EDGE_BOTTOM_RIGHT } Edge;

bool desktop_start(const char *app_id, Err *err);            // connects to the display server; app_id is also the window class
void desktop_stop(void);
bool desktop_next_event(Event *out, int timeout_ms);         // -1 waits for ever. False when the display server is gone
void desktop_wake(void);                                     // from any thread: makes desktop_next_event return
bool desktop_prefers_dark(void);
bool desktop_prefers_subpixel(void);                         // text with coloured edges, as set in the system

// The program draws its own title bar, so the window has no system frame. Sizes here are in points: pixels = points * scale.
typedef struct { const char *title; int width, height, min_width, min_height; bool hidden; } WindowOptions;
Window *window_open(const WindowOptions *o, Err *err);
void window_close(Window *w);
float window_scale(const Window *w);                         // 1.0 at 96 DPI
void window_size(const Window *w, int *width, int *height);  // pixels
WindowState window_state(const Window *w);
void window_show(Window *w);                                 // also restores it and brings it to the front
void window_hide(Window *w);
void window_minimize(Window *w);
void window_toggle_maximize(Window *w);
// Both hand a drag to the system while the button is down, and EV_MOUSE_UP follows at once. Start a move on the first EV_MOUSE_MOVE after
// the press, not on the press itself: otherwise the system swallows the second click of a double click. Resizing can start on the press.
void window_start_move(Window *w);
void window_start_resize(Window *w, Edge edge);
void window_set_cursor(Window *w, Cursor c);
void window_set_maximize_button(Window *w, Rect r);          // where the app draws it, so that Windows 11 shows its snap layouts there
void window_set_icon(Window *w, const u32 *argb, int width, int height);  // icons are 0xAARRGGBB, not premultiplied
void *window_native(const Window *w);                        // HWND on Windows

// The picture: 0xFFRRGGBB, valid until the next EV_RESIZE. Shared with the display server where possible, so drawing goes straight
// into the memory it reads. Ask for it before drawing each frame: that waits until the last one has been read.
u32 *window_pixels(Window *w, int *stride);                  // stride in pixels
void window_present(Window *w, const Rect *changed, size_t count);  // count 0 means all of it

char *clipboard_get(Arena *a);                               // NULL when it holds no text
void clipboard_set(const char *text);

bool hotkey_register(int id, u8 mods, int key, Err *err);    // system-wide; mods may have SHORTCUT_REPEATS
void hotkey_unregister(int id);

// A menu is a flat list: an item followed by deeper ones is a submenu. `mark` says how an item that can be checked looks.
typedef enum { MARK_NONE, MARK_CHECK, MARK_RADIO } TrayMark;
typedef struct { int id; const char *label; bool checked, separator, disabled; u8 depth, mark; } TrayItem;
// The first line of the tooltip is its title, which screen readers also read out.
typedef struct { const char *title, *heading, *text; } TrayText;  // the icon's name; the tooltip's first line and the rest (Windows: only the rest)
bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count);  // call again to change it
void tray_hide(void);
bool notify(const char *title, const char *text);            // desktop notification

// The app goes on while the system's file dialog is open. EV_DIALOG tells that the person is done with it.
typedef enum { DIALOG_OPEN_FILE, DIALOG_SAVE_FILE, DIALOG_OPEN_FOLDER } DialogKind;
typedef struct {
    DialogKind kind;
    const char *title;
    const char *name;                                        // to suggest for a new file, or NULL
    const char *filter;                                      // the only extension to show, without the dot, or NULL
} DialogOptions;
bool dialog_open(const DialogOptions *o);                    // false, and nothing happens, while another one is open
const char *dialog_path(void);                               // what was chosen, until the next dialog_open(). NULL when it was cancelled
bool open_url(const char *url);
