// Everything that we know about the X server, and what the files in this folder call of each other.
//
//   protocol.h, connection.c    the socket: requests out, replies and events in
//   open.c                      finding the server and signing on
//   requests.h, requests.c      the core protocol's requests
//   x11.c                       start and stop, and which file an event is for
//   window.c, window_hints.c    the window, and what the window manager is told about it
//   picture.c                   the window's pixels
//   keyboard.c, keymap.c        keys, and the layout as the server sends it
//   pointer.c, xinput2.c        the mouse, and smooth scrolling
//   cursor.c                    the pointer's shape
//   clipboard.c, shortcuts.c, settings.c
#pragma once
#include "base/buf.h"
#include "base/error.h"
#include "../keyboard.h"
#include "base/wire.h"
#include "backend.h"
#include "requests.h"

// ---- atoms

#define X11_ATOMS(X)                                                 \
    X(A_UTF8_STRING, "UTF8_STRING")                                  \
    X(A_WM_PROTOCOLS, "WM_PROTOCOLS")                                \
    X(A_WM_DELETE_WINDOW, "WM_DELETE_WINDOW")                        \
    X(A_WM_CHANGE_STATE, "WM_CHANGE_STATE")                          \
    X(A_NET_WM_PING, "_NET_WM_PING")                                 \
    X(A_NET_WM_SYNC_REQUEST, "_NET_WM_SYNC_REQUEST")                 \
    X(A_NET_WM_SYNC_REQUEST_COUNTER, "_NET_WM_SYNC_REQUEST_COUNTER") \
    X(A_NET_WM_NAME, "_NET_WM_NAME")                                 \
    X(A_NET_WM_PID, "_NET_WM_PID")                                   \
    X(A_NET_WM_ICON, "_NET_WM_ICON")                                 \
    X(A_NET_WM_WINDOW_TYPE, "_NET_WM_WINDOW_TYPE")                   \
    X(A_NET_WM_WINDOW_TYPE_NORMAL, "_NET_WM_WINDOW_TYPE_NORMAL")     \
    X(A_NET_WM_STATE, "_NET_WM_STATE")                               \
    X(A_NET_WM_STATE_MAXIMIZED_VERT, "_NET_WM_STATE_MAXIMIZED_VERT") \
    X(A_NET_WM_STATE_MAXIMIZED_HORZ, "_NET_WM_STATE_MAXIMIZED_HORZ") \
    X(A_NET_WM_MOVERESIZE, "_NET_WM_MOVERESIZE")                     \
    X(A_NET_ACTIVE_WINDOW, "_NET_ACTIVE_WINDOW")                     \
    X(A_NET_STARTUP_ID, "_NET_STARTUP_ID")                           \
    X(A_NET_STARTUP_INFO_BEGIN, "_NET_STARTUP_INFO_BEGIN")           \
    X(A_NET_STARTUP_INFO, "_NET_STARTUP_INFO")                       \
    X(A_MOTIF_WM_HINTS, "_MOTIF_WM_HINTS")                           \
    X(A_XSETTINGS_SELECTION, "_XSETTINGS_S0")                        \
    X(A_XSETTINGS_SETTINGS, "_XSETTINGS_SETTINGS")                   \
    X(A_MANAGER, "MANAGER")                                          \
    X(A_CLIPBOARD, "CLIPBOARD")                                      \
    X(A_TARGETS, "TARGETS")                                          \
    X(A_TIMESTAMP, "TIMESTAMP")                                      \
    X(A_INCR, "INCR")                                                \
    X(A_TEXT, "TEXT")                                                \
    X(A_TEXT_PLAIN, "text/plain")                                    \
    X(A_TEXT_PLAIN_UTF8, "text/plain;charset=utf-8")                 \
    X(A_CLIP_DATA, "ASUSDISPLAY_CLIPBOARD")
#define X11_ATOM_INDEX(index, name) index,
typedef enum { X11_ATOMS(X11_ATOM_INDEX) X11_ATOM_COUNT } X11AtomIndex;

// ---- state
// Any file may read all of it. The type of a member says which file it belongs to, and only that
// one changes it; the others call its functions. The exception is x11.c, which clears everything at
// the end.

// open.c
typedef struct {
    u32 root, root_visual;
    int width, height;
    // 24 bits with 8 for each colour, or 0.
    u32 rgb_visual;
    // The same with transparency, or 0.
    u32 argb_visual;
} XScreen;

// keyboard.c, with the map read by keymap.c
typedef struct {
    Keymap map;
    Compose compose;
    // The keycode that went down last, 0 when it is up again.
    u8 held;
} X11Keyboard;

// A click: where it was in the window and on the screen, and which MOD_ keys were held.
typedef struct {
    int button, x, y, root_x, root_y;
    u8 mods;
} X11Press;

// A scroll axis counts up for ever; what matters is how far it went since last time.
typedef struct {
    u16 device, number;
    bool horizontal;
    // How far one step of a wheel is.
    double increment;
    double last;
} X11ScrollAxis;

// pointer.c has the last press, xinput2.c the rest.
typedef struct {
    X11Press last_press;
    // Where the app was told that the pointer is.
    bool known;
    int x, y;
    X11ScrollAxis axes[32];
    size_t axis_count;
    // The number of the request that told where the axes stand, as events carry it.
    u16 axes_asked;
} X11Pointer;

// clipboard.c
typedef struct {
    // Our text while we own the clipboard.
    char *owned;
    // While we wait for someone else's.
    struct {
        bool waiting, in_parts, refused;
        u32 target;
        Buf text;
    } incoming;
} X11Clipboard;

// shortcuts.c
typedef struct {
    int id, key;
    // `keycode` is 0 when the key couldn't be had.
    u8 mods, keycode;
    // Not again while the keys are held down.
    bool once;
} X11Shortcut;

// cursor.c
typedef struct {
    // 0 until the pointer first needs that shape.
    u32 made[CURSOR_COUNT];
    // The server's own shapes, and the format of pictures with transparency; 0 until needed.
    u32 font, argb_format;
} X11Cursors;

// window.c
typedef struct {
    u32 id, gc, colormap;
    int depth;
    // The size the server reported last. The app may not have taken it yet.
    int asked_width, asked_height;
    // The window manager waits for this counter to reach a value when a new size has been drawn.
    struct {
        u32 counter, low, high;
        bool wanted;
    } sync;
} X11Window;

// picture.c
typedef struct {
    // In memory that the server reads directly where it can.
    u32 *pixels;
    int width, height, stride;
    size_t bytes;
    // The server's name for the shared memory, 0 when it is not shared.
    u32 segment;
    // How to give the memory back.
    bool mapped_file;
    // The app has drawn something in it.
    bool drawn;
    // The request after which the server has read it.
    u32 last_present;
} X11Picture;

typedef struct {
    XConnection connection;
    XScreen screen;
    struct {
        XExtension randr, render, shm, sync, xinput, xkb;
    } extensions;
    u32 atoms[X11_ATOM_COUNT];
    X11Purpose purpose;
    // The person chose another layout, which isn't loaded yet.
    bool layout_changed;
    // Never shown; it owns the clipboard.
    u32 helper_window;
    // The server's clock at the last key press or click.
    u32 time;
    // settings.c: the window that holds the desktop's settings, or 0.
    u32 settings_window;
    X11Keyboard keyboard;
    X11Pointer pointer;
    X11Clipboard clipboard;
    struct {
        X11Shortcut at[64];
        size_t count;
        // The keycode that went down last, 0 after a key was let go.
        u8 held;
    } shortcuts;
    X11Cursors cursors;
    X11Window window;
    X11Picture picture;
} X11;
extern X11 x11;

static inline u32 atom(X11AtomIndex i) {
    return x11.atoms[i];
}

// ---- x11.c

// A key or a button went down at this time of the server's.
void x11_person_acted(u32 time);

// ---- window.c and window_hints.c

void x11_window_event(const XEvent *e);
void x11_window_settings_changed(void);
// What a new window tells the window manager about itself.
void x11_set_hints(void);
void x11_set_size_hints(void);
// The launcher shows a busy pointer until it hears that the window is there.
void x11_finish_startup(void);

// ---- picture.c

void x11_picture_resize(int width, int height);
void x11_picture_present(const Rect *changed, size_t count);
void x11_picture_free(void);

// ---- keyboard.c and keymap.c

bool x11_keyboard_start(Err *err);
void x11_keyboard_load_map(void);
void x11_key_event(const XInputEvent *e);
// What is typed next has nothing to do with the keys before it.
void x11_keyboard_forget(void);
void x11_keyboard_stop(void);
// Decodes the server's answer to a question for its layout.
bool x11_keymap_read(Keymap *map, const u8 *reply, size_t len);

// ---- pointer.c and xinput2.c

void x11_pointer_event(const XEvent *e);
// A button went down or up at this place; `number` is the server's.
void x11_button(bool pressed, int number, X11Press at, u32 time);
void x11_xinput2_start(void);
void x11_xinput2_event(const XGenericEvent *e, size_t len);
void x11_xinput2_pointer_entered(void);

// ---- cursor.c, clipboard.c, shortcuts.c, settings.c

void x11_cursor_show(Cursor c);
void x11_cursors_free(void);
void x11_clipboard_event(const XEvent *e);
void x11_clipboard_forget(void);
// True when the key was pressed for a shortcut.
bool x11_shortcut_event(const XInputEvent *e);
// After the keyboard layout changed.
void x11_shortcuts_grab_again(void);
void x11_settings_start(void);
void x11_settings_event(const XEvent *e);
