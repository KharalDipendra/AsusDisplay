// The Wayland protocol, spoken over the compositor's Unix socket. Both sides make objects, numbered per connection; a message goes to
// one object, and its code says which of the object's requests or events it is.
//
// Sending:   wl_call(surface, SURFACE_COMMIT);  wl_call(pointer, POINTER_SET_CURSOR, serial, surface, x, y);
//            wl_begin(toplevel, TOPLEVEL_SET_TITLE); wl_put_text("x"); wl_end();
// Reading:   for (WlEvent e; wl_next(&e);) { u32 serial = wl_u32(&e); int x = wl_i32(&e); ... }
#pragma once
#include "desktop/desktop_linux.h"

// What an object of ours is, to find out whom an event concerns.
typedef enum {
    WL_NONE, WL_DISPLAY, WL_REGISTRY, WL_SYNC, WL_FRAME, WL_COMPOSITOR, WL_SHM, WL_POOL, WL_BUFFER, WL_SURFACE, WL_SEAT, WL_POINTER, WL_KEYBOARD,
    WL_OUTPUT, WL_DATA_MANAGER, WL_DATA_DEVICE, WL_DATA_SOURCE, WL_DATA_OFFER, WL_WM_BASE, WL_XDG_SURFACE, WL_TOPLEVEL, WL_DECORATION_MANAGER,
    WL_DECORATION, WL_VIEWPORTER, WL_VIEWPORT, WL_SCALE_MANAGER, WL_FRACTIONAL_SCALE, WL_SHAPE_MANAGER, WL_SHAPE_DEVICE, WL_ACTIVATION,
} WlKind;

enum { DISPLAY_SYNC = 0, DISPLAY_GET_REGISTRY = 1 };
enum { REGISTRY_BIND = 0 };
enum { COMPOSITOR_CREATE_SURFACE = 0 };
enum { SHM_CREATE_POOL = 0, POOL_CREATE_BUFFER = 0, POOL_DESTROY = 1, BUFFER_DESTROY = 0 };
enum { SURFACE_DESTROY = 0, SURFACE_ATTACH = 1, SURFACE_FRAME = 3, SURFACE_COMMIT = 6, SURFACE_SET_BUFFER_SCALE = 8, SURFACE_DAMAGE_BUFFER = 9 };
enum { SEAT_GET_POINTER = 0, SEAT_GET_KEYBOARD = 1, POINTER_SET_CURSOR = 0, POINTER_RELEASE = 1, KEYBOARD_RELEASE = 0 };
enum { DATA_MANAGER_CREATE_SOURCE = 0, DATA_MANAGER_GET_DEVICE = 1, SOURCE_OFFER = 0, SOURCE_DESTROY = 1, DEVICE_SET_SELECTION = 1,
       OFFER_RECEIVE = 1, OFFER_DESTROY = 2 };
enum { WM_BASE_GET_XDG_SURFACE = 2, WM_BASE_PONG = 3 };
enum { XDG_SURFACE_DESTROY = 0, XDG_SURFACE_GET_TOPLEVEL = 1, XDG_SURFACE_SET_GEOMETRY = 3, XDG_SURFACE_ACK_CONFIGURE = 4 };
enum { TOPLEVEL_DESTROY = 0, TOPLEVEL_SET_TITLE = 2, TOPLEVEL_SET_APP_ID = 3, TOPLEVEL_MOVE = 5, TOPLEVEL_RESIZE = 6, TOPLEVEL_SET_MIN_SIZE = 8,
       TOPLEVEL_SET_MAXIMIZED = 9, TOPLEVEL_UNSET_MAXIMIZED = 10, TOPLEVEL_SET_MINIMIZED = 13 };
enum { DECORATION_MANAGER_GET = 1, DECORATION_DESTROY = 0, DECORATION_SET_MODE = 1 };
enum { VIEWPORTER_GET_VIEWPORT = 1, VIEWPORT_DESTROY = 0, VIEWPORT_SET_DESTINATION = 2 };
enum { SCALE_MANAGER_GET = 1, FRACTIONAL_SCALE_DESTROY = 0 };
enum { SHAPE_MANAGER_GET_POINTER = 1, SHAPE_DEVICE_DESTROY = 0, SHAPE_DEVICE_SET_SHAPE = 1 };
enum { ACTIVATION_ACTIVATE = 2 };

// ---------------------------------------------------------------- wayland_linux.c: the connection

bool wl_open(Err *err);
void wl_close(void);
u32 wl_new(WlKind kind);                                              // the number for a new object, to pass in the request that makes it
void wl_forget(u32 object);                                           // events that are still on their way to it are dropped

void wl_begin(u32 object, u32 request);
void wl_put(u32 word);
void wl_put_text(const char *s);
void wl_put_fd(int fd);                                               // goes along with the message; stays ours to close
void wl_end(void);
void wl_send_words(u32 object, u32 request, const u32 *words, size_t count);
#define wl_call(object, request, ...) \
    wl_send_words((object), (request), (const u32[]){0, ##__VA_ARGS__} + 1, sizeof((const u32[]){0, ##__VA_ARGS__}) / sizeof(u32) - 1)

typedef struct { u32 object, code; WlKind kind; const u8 *at, *end; bool ok; } WlEvent;
bool wl_next(WlEvent *e);                                             // the next event that has arrived; valid until the next call
bool wl_wait(int timeout_ms);                                         // for more to arrive
// Each gives 0 or "" when the message is too short, and `ok` turns false.
u32 wl_u32(WlEvent *e);
static inline i32 wl_i32(WlEvent *e) { return (i32)wl_u32(e); }
static inline double wl_fixed(WlEvent *e) { return wl_i32(e) / 256.0; }
const char *wl_text(WlEvent *e);
Bytes wl_array(WlEvent *e);
int wl_take_fd(void);                                                 // the descriptor that came with an event, ours to close, or -1

// ---------------------------------------------------------------- wayland_desktop_linux.c: what the compositor offers

typedef struct { u32 name, object; int scale; bool shows_window; } WlOutput;
typedef struct {
    u32 compositor, shm, seat, wm_base, data_manager;
    u32 decorations, viewporter, scales, shapes, activation;          // 0 when the compositor lacks it
    int compositor_version, seat_version, wm_base_version;
    u32 pointer, keyboard, data_device;
    WlOutput outputs[16];
    size_t output_count;
} WlDesktop;
extern WlDesktop wl;
bool wl_round_trip(void);                                             // waits until the compositor has handled everything sent so far

void wl_window_event(WlEvent *e);                                     // surface, xdg_surface, toplevel, fractional scale, buffer, frame
void wl_outputs_changed(void);
u32 wl_window_surface(void);
float wl_scale(void);

void wl_input_event(WlEvent *e);                                      // pointer and keyboard
void wl_input_start(u32 capabilities);
void wl_input_left_window(void);                                       // our window is gone, so nobody else will say so
void wl_input_stop(void);
// The compositor's numbers for the last events of these kinds, and which button went down where.
typedef struct { u32 key_or_button, button; int button_pressed, x, y; } WlSerials;
WlSerials wl_serials(void);

void wl_clipboard_event(WlEvent *e);                                  // data device, source and offer
void wl_clipboard_stop(void);

// A buffer in memory shared with the compositor.
typedef struct { u32 id; u32 *pixels; int width, height; size_t bytes; } WlMemory;
bool wl_memory_make(WlMemory *m, int width, int height, bool see_through);
void wl_memory_free(WlMemory *m);

// ---------------------------------------------------------------- keymap_text_linux.c, symbol_names_linux.c

bool keymap_read_text(Keymap *map, const char *text);                 // the text form of a keyboard layout, as compositors send it
u32 symbol_from_name(const char *name, size_t len);                   // "eacute"; 0 for one we do not know
