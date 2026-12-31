// Everything that we know about the Wayland compositor, and what the files in this folder call of
// each other.
//
//   protocol.h, connection.c    the socket: requests out, events in
//   requests.h, requests.c      the requests that we make
//   wayland.c                   start and stop, what there is, and which file an event is for
//   window.c, picture.c         the window with its size and scale, and its pixels
//   shared_buffer.c             memory that the compositor can read
//   pointer.c, cursor.c         the mouse, and the pointer's shape
//   keyboard.c, keymap*.c, symbol_names.c    keys, and the layout as the compositor sends it
//   clipboard.c
#pragma once
#include "base/types.h"
#include "../keyboard.h"
#include "base/memory.h"
#include "base/wire.h"
#include "backend.h"
#include "requests.h"

// ---- state
// Any file may read all of it. The type of a member says which file it belongs to, and only that
// one changes it; the others call its functions. The exception is wayland_stop(), which clears
// everything at the end.

// wayland.c: the objects that the compositor offers to everybody.
typedef struct {
    u32 compositor, shm, seat, wm_base, data_device_manager;
    // 0 when the compositor lacks it.
    u32 decoration_manager, viewporter, fractional_scale_manager, cursor_shape_manager, activation;
    int compositor_version, seat_version;
} WaylandGlobals;

// wayland.c: a monitor.
typedef struct {
    // By which the registry announced it, and the object.
    u32 name, object;
    int scale;
    bool shows_window;
} WaylandOutput;

// shared_buffer.c: a picture in memory that the compositor reads directly.
typedef struct {
    // Its wl_buffer, 0 when there is none.
    u32 id;
    u32 *pixels;
    int width, height;
    size_t bytes;
} WaylandBuffer;

// window.c
typedef struct {
    // 0 while no window is open.
    u32 surface, xdg_surface, toplevel, decoration, viewport, fractional_scale;
    // The size the compositor asked for last, and the one when not maximised. All sizes in here are
    // in the compositor's units, which are the app's points.
    int width, height, normal_width, normal_height;
    // A configuration comes in pieces; this one isn't complete yet.
    struct {
        int width, height;
        bool maximized;
    } announced;
    // The number of the last configuration, 0 before the first.
    u32 configured;
    // What the compositor says of the scale, 0 where it says nothing.
    int scale_in_120ths, whole_scale;
    float scale;
} WaylandWindow;

// picture.c, and so is the next one.
typedef struct {
    WaylandBuffer memory;
    // The compositor may be reading it.
    bool busy;
    // What was drawn since this buffer was last shown.
    Rect stale;
} WaylandPictureBuffer;

typedef struct {
    // The app draws here.
    u32 *pixels;
    int width, height;
    // The size of the window that it is for, in points.
    int window_width, window_height;
    // The number of the configuration that it answers, 0 when that is done, and of the last one
    // answered.
    u32 to_confirm, confirmed;
    // The app was told a new size and hasn't drawn it yet.
    bool awaited;
    // Since the last picture that was shown.
    Rect changed;
    // The callback that tells when to show the next one, 0 when we may at once.
    u32 frame;
    WaylandPictureBuffer buffers[4];
} WaylandPicture;

// pointer.c
typedef struct {
    // The wl_pointer, 0 while there is no mouse.
    u32 object;
    // It is over our window. The compositor wants to hear the event's number again when we change
    // the shape.
    bool inside;
    u32 enter_serial;
    // In pixels.
    int x, y;
    // The last button that went down, and that event's number: a drag needs it.
    int pressed_button;
    u32 press_serial;
    // Collected until the pointer's frame event; [0] is vertical and [1] horizontal.
    struct {
        bool any;
        double distance[2], steps[2];
    } scroll;
} WaylandPointer;

// cursor.c
typedef struct {
    // Which one the compositor or we show now; CURSOR_COUNT when we can't know.
    Cursor shown;
    float shown_scale;
    // The compositor draws it.
    u32 shape_device;
    // Or we do.
    u32 surface;
    WaylandBuffer image;
} WaylandCursor;

// keyboard.c
typedef struct {
    // The wl_keyboard, 0 while there is none.
    u32 object;
    Keymap map;
    // The STATE_ bits that are in force, and which of the person's layouts is in use.
    u8 state;
    int group;
    Compose compose;
    // The compositor leaves repeating to us. `keycode` is 0 when no key is held.
    struct {
        int per_second, delay_ms;
        u8 keycode;
        u64 due;
    } repeat;
} WaylandKeyboard;

// clipboard.c: someone else's text, or what else they copied.
typedef struct {
    u32 id;
    // The best form in which there is text, see clipboard.c.
    size_t type;
} WaylandOffer;

// clipboard.c
typedef struct {
    u32 device;
    // Our text while we own the clipboard, and the object that offers it.
    char *owned;
    u32 source;
    // What is on the clipboard, and an offer of which we don't know yet what it is for.
    WaylandOffer current, announced;
} WaylandClipboard;

typedef struct {
    WaylandConnection connection;
    u32 registry, sync_callback;
    WaylandGlobals globals;
    WaylandOutput outputs[16];
    size_t output_count;
    // Displays that appear from now on are news.
    bool started;
    // The number of the last key press or click, by which we may take the clipboard.
    u32 input_serial;
    WaylandPointer pointer;
    WaylandCursor cursor;
    WaylandKeyboard keyboard;
    WaylandClipboard clipboard;
    WaylandWindow window;
    WaylandPicture picture;
} Wayland;
extern Wayland wayland;

// ---- wayland.c

// Waits until the compositor has handled everything sent so far.
bool wayland_round_trip(void);
// The window came onto an output or left it.
void wayland_output_shows_window(u32 output, bool shows);
void wayland_outputs_lost_window(void);
// A key or a button went down in the event of this number.
void wayland_person_acted(u32 serial);

// ---- window.c

// Of its surfaces and the scale.
void wayland_window_event(WaylandEvent *e);
// An output came, went or has another scale.
void wayland_outputs_changed(void);

// ---- picture.c

// To be called when the window's surface is gone.
void wayland_picture_free(void);
// The window has a new configuration with the size that the picture has.
void wayland_picture_same_size(void);
void wayland_picture_frame_done(u32 callback);
void wayland_picture_buffer_released(u32 buffer);

// ---- shared_buffer.c

bool shared_buffer_make(WaylandBuffer *b, int width, int height, u32 format);
void shared_buffer_free(WaylandBuffer *b);

// ---- pointer.c and cursor.c

void wayland_pointer_start(void);
void wayland_pointer_stop(void);
void wayland_pointer_event(WaylandEvent *e);
// The surface that it was over is gone, or it left it.
void wayland_pointer_left(void);
// The pointer comes with whatever shape the last window gave it.
void wayland_cursor_forget(void);
// To be called before the pointer is given back.
void wayland_cursor_pointer_gone(void);
void wayland_cursor_free(void);

// ---- keyboard.c, keymap.c and symbol_names.c

void wayland_keyboard_start(void);
void wayland_keyboard_stop(void);
void wayland_keyboard_event(WaylandEvent *e);
void wayland_keyboard_focus(bool in);
// Reads the text form of a keyboard layout, as compositors send it.
bool wayland_keymap_read(Keymap *map, const char *text);
// How many symbols a group of a key can have here.
enum { KEYMAP_LEVELS = 8 };
// The type of a key whose layout doesn't say, by one group of its symbols.
const char *guess_key_type(const u32 symbols[KEYMAP_LEVELS], int levels);
// The symbol called "eacute", say; 0 for one we do not know.
u32 symbol_from_name(const char *name, size_t len);

// ---- clipboard.c

void wayland_clipboard_start(void);
void wayland_clipboard_stop(void);
void wayland_clipboard_event(WaylandEvent *e);
