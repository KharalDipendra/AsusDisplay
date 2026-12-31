// What the Linux files of the desktop layer share.
//
//   window_linux.c, desktop_linux.c     what the app calls, and the loop that feeds the event queue
//   x11_*.c                             the same for an X server; x11.h is the protocol
//   wayland_*.c                         the same for a Wayland compositor, with keymap_text_linux.c to read its keyboard layouts
//   bus, tray, portal, keyboard, cursor for both
#pragma once
#include "desktop/dbus/dbus.h"
#include "desktop.h"
#include "keyboard.h"
#include "desktop/x11/x11.h"

typedef enum {
    A_UTF8_STRING, A_WM_PROTOCOLS, A_WM_DELETE_WINDOW, A_WM_CHANGE_STATE, A_NET_WM_PING, A_NET_WM_SYNC_REQUEST,
    A_NET_WM_SYNC_REQUEST_COUNTER, A_NET_WM_NAME, A_NET_WM_PID, A_NET_WM_ICON, A_NET_WM_WINDOW_TYPE, A_NET_WM_WINDOW_TYPE_NORMAL,
    A_NET_WM_STATE, A_NET_WM_STATE_MAXIMIZED_VERT, A_NET_WM_STATE_MAXIMIZED_HORZ, A_NET_WM_STATE_HIDDEN, A_NET_WM_MOVERESIZE,
    A_NET_ACTIVE_WINDOW, A_NET_STARTUP_ID, A_NET_STARTUP_INFO_BEGIN, A_NET_STARTUP_INFO, A_MOTIF_WM_HINTS, A_XSETTINGS_SELECTION,
    A_XSETTINGS_SETTINGS, A_MANAGER, A_CLIPBOARD, A_TARGETS, A_TIMESTAMP, A_INCR, A_TEXT, A_TEXT_PLAIN, A_TEXT_PLAIN_UTF8, A_CLIP_DATA,
    ATOM_COUNT_OURS,
} AtomIndex;

// What the desktop's settings say. Read from the XSETTINGS manager and the X resources.
typedef struct {
    float scale;
    int cursor_size, double_click_ms;
    char cursor_theme[64];
    bool subpixel;
    bool dark;                                                        // the toolkit theme's name says so
} DesktopSettings;

typedef struct {
    bool wayland;                                                     // the window is a Wayland one, and X, if open, only has shortcuts
    X11 x;
    u32 atom[ATOM_COUNT_OURS];
    u32 helper;                                                       // a window that is never shown: owns the clipboard
    u32 time;                                                         // the server's clock at the last key press or click
    char app_id[64];
    char activation_token[256];                                       // whoever was clicked on lets our window come to the front with this
    char startup_id[256];                                             // X11: the launch in the menu that we are the answer to
    Keymap keymap;
    X11Extension xkb, xinput, randr, shm, sync, render;               // major 0 when the server lacks it
    DesktopSettings settings;
    u32 settings_manager;                                             // the window that holds the XSETTINGS, or 0
    u32 cursor_font, argb_format;                                     // looked up when first needed
} Desktop;
extern Desktop desktop;

// desktop_linux.c
void push_event(Event e);
bool event_waiting(EventKind kind);
bool pump_events(int timeout_ms);                                     // waits for something and handles it; false when nothing came
bool display_gone(void);                                              // the display server hung up
int count_clicks(int button, int x, int y, u32 time);                 // for a press: 2 when it makes a double click
enum { LINES_PER_STEP = 3 };                                          // of a mouse wheel

// cursor_linux.c
void cursor_settings(DesktopSettings *s);                             // fills in the theme and size where nothing said them
typedef struct { int width, height, hot_x, hot_y; u32 *pixels; } CursorImage;
bool cursor_load(Arena *a, Cursor c, const char *theme, int size, CursorImage *out);

// x11_picture_linux.c: the pixels, in memory that the X server reads directly where it can
typedef struct {
    u32 *pixels;
    int width, height, stride;
    size_t bytes;
    u32 segment;                                                      // the server's name for the shared memory, 0 when it is not shared
    bool mapped_file;                                                 // how to give the memory back
    u32 last_present;                                                 // the request after which the server has read it
} Picture;
void picture_resize(Picture *p, int width, int height);
void picture_present(Picture *p, u32 window, u32 gc, int depth, const Rect *changed, size_t count);
void picture_free(Picture *p);

struct Window {
    bool open;
    char title[128];
    int want_width, want_height, min_width, min_height;               // points
    int width, height;                                                // what the app was told
    float scale;
    bool visible, maximized, minimized, focused;
    Cursor cursor;
    // For X11
    u32 id, gc, colormap;
    int depth;
    int asked_width, asked_height;                                    // the size the server reported last
    bool placed;                                                      // x, y is where it was when it was hidden
    int x, y;
    bool drawn;                                                       // the picture holds something to show
    Picture picture;
    u32 cursors[CURSOR_COUNT];
    u32 sync_counter, sync_low, sync_high;                            // tells the window manager when a new size has been drawn
    bool sync_wanted;
};
extern struct Window the_window;                                      // there is one at a time
void window_apply_size(int width, int height);                        // when EV_RESIZE is handed out

// ---------------------------------------------------------------- X11

// x11_desktop_linux.c
bool x_start(Err *err);
void x_stop(void);
bool x_handle_events(void);
void ask_manager(AtomIndex message, u32 window, const u32 data[5]);   // sends a client message to the window manager

// x11_settings_linux.c, x11_cursor_linux.c
void x_settings_watch(void);
DesktopSettings x_settings_read(void);
u32 x_cursor_make(Cursor c);                                          // an X cursor; free it with X_FREE_CURSOR

// x11_window_linux.c
bool x_window_open(Window *w, Err *err);
void x_window_close(Window *w);
void x_window_show(Window *w);
void x_window_hide(Window *w);
void x_window_minimize(Window *w);
void x_window_toggle_maximize(Window *w);
void x_window_start_move(Window *w);
void x_window_start_resize(Window *w, Edge edge);
void x_window_set_cursor(Window *w, Cursor c);
void x_window_set_icon(Window *w, const u32 *argb, int width, int height);
void x_window_apply_size(int width, int height);
u32 *x_window_pixels(Window *w, int *stride);
void x_window_present(Window *w, const Rect *changed, size_t count);
void x_window_event(const u8 *event, size_t len);
void x_window_settings_changed(void);

// x11_input_linux.c
void x_input_start(u32 window);
bool x_input_event(const u8 *event, size_t len);                      // true when it was a key or the mouse
void x_input_forget_keys(void);                                       // the keyboard went elsewhere
typedef struct { int root_x, root_y, x, y, button; } Press;           // where a button last went down, on the desktop and in the window
Press x_last_press(void);

// x11_clipboard_linux.c, x11_shortcuts_linux.c
char *x_clipboard_get(Arena *a);
void x_clipboard_set(const char *text);
void x_clipboard_event(const u8 *event);
void x_clipboard_stop(void);
bool x_shortcut_register(int id, u8 mods, int key, Err *err);
void x_shortcut_unregister(int id);
bool x_shortcut_event(const u8 *event);                               // true when the key press was one of ours
void x_shortcuts_grab_again(void);                                    // after the keyboard layout changed

// ---------------------------------------------------------------- Wayland

// wayland_desktop_linux.c
bool wl_start(Err *err);                                              // false when there is no compositor or it lacks something we need
void wl_stop(void);
bool wl_handle_events(void);

// wayland_linux.c
int wl_fd(void);
bool wl_gone(void);
void wl_flush(void);

// wayland_window_linux.c
bool wl_window_open(Window *w, bool shown, Err *err);
void wl_window_close(void);
void wl_window_show(Window *w);
void wl_window_hide(Window *w);
void wl_window_minimize(void);
void wl_window_toggle_maximize(const Window *w);
void wl_window_start_move(void);
void wl_window_start_resize(Edge edge);
void wl_window_apply_size(int width, int height);
u32 *wl_window_pixels(int *stride);
void wl_window_present(const Rect *changed, size_t count);

// wayland_input_linux.c, wayland_clipboard_linux.c
void wl_show_cursor(void);
int wl_next_repeat(void);                                             // milliseconds until a held key repeats, -1 when none is held
void wl_repeat_key(void);                                             // does it, if it is time
char *wl_clipboard_get(Arena *a);
void wl_clipboard_set(const char *text);

// ---------------------------------------------------------------- D-Bus

// bus_linux.c
int bus_fds(int fds[2]);
void bus_start(void);
void bus_stop(void);
void bus_read(void);
DBus *session_bus(void);                                              // NULL when there is none

// tray_linux.c and portal_linux.c: true when the message was theirs
bool tray_message(DBus *bus, const DBusMessage *m);
bool portal_message(DBus *bus, const DBusMessage *m);
void portal_start(void);                                              // asks for the dark-mode preference
void portal_lost(void);                                               // the bus is gone, and the file dialog with it
void dialog_program_check(void);                                      // after a wake-up: the program that shows the file dialog may have ended
bool portal_prefers_dark(bool otherwise);
