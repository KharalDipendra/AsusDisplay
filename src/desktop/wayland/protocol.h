// The Wayland protocol as it goes over the socket. docs: wayland.freedesktop.org, "Wayland
// Protocol".
//
// Both sides make objects, which are numbers. A message goes to one object and has an opcode, which
// says which of the object's requests or events it is, and then its arguments in 32-bit words. File
// descriptors travel next to the words, in one queue for the whole connection. Requests wait in a
// buffer until wayland_flush(). There are no answers to requests, only events.
#pragma once
#include "base/error.h"

// ---- objects

// What an object is, to find out whom an event concerns. The names are those of the interfaces.
typedef enum {
    NO_OBJECT,
    WL_DISPLAY,
    WL_REGISTRY,
    WL_CALLBACK_SYNC,
    WL_CALLBACK_FRAME,
    WL_COMPOSITOR,
    WL_SHM,
    WL_SHM_POOL,
    WL_BUFFER,
    WL_SURFACE,
    WL_SEAT,
    WL_POINTER,
    WL_KEYBOARD,
    WL_OUTPUT,
    WL_DATA_DEVICE_MANAGER,
    WL_DATA_DEVICE,
    WL_DATA_SOURCE,
    WL_DATA_OFFER,
    XDG_WM_BASE,
    XDG_SURFACE,
    XDG_TOPLEVEL,
    ZXDG_DECORATION_MANAGER,
    ZXDG_TOPLEVEL_DECORATION,
    WP_VIEWPORTER,
    WP_VIEWPORT,
    WP_FRACTIONAL_SCALE_MANAGER,
    WP_FRACTIONAL_SCALE,
    WP_CURSOR_SHAPE_MANAGER,
    WP_CURSOR_SHAPE_DEVICE,
    XDG_ACTIVATION,
} WaylandInterface;

// The connection itself is the first object.
enum { DISPLAY_OBJECT = 1 };

// The number for a new object, to pass in the request that makes it.
u32 new_object(WaylandInterface interface);
// Events that are still on their way to it are dropped.
void forget_object(u32 object);

// ---- the connection

enum { WAYLAND_OUT_SIZE = 64 * 1024, WAYLAND_IN_SIZE = 128 * 1024, WAYLAND_FDS_AT_ONCE = 28 };

typedef struct {
    // Once the compositor has hung up every call is harmless.
    enum { CONNECTION_CLOSED, CONNECTION_OPEN, CONNECTION_HUNG_UP } state;
    // Ours to close unless it is closed.
    int fd;

    u8 out[WAYLAND_OUT_SIZE];
    size_t out_len;
    // Where the message that is being written starts.
    size_t message;
    int out_fds[WAYLAND_FDS_AT_ONCE];
    size_t out_fd_count;

    u8 in[WAYLAND_IN_SIZE];
    size_t in_start, in_end;
    int in_fds[WAYLAND_FDS_AT_ONCE * 4];
    size_t in_fd_count;

    // The WaylandInterface of every object of ours, by its number.
    u8 *interfaces;
    size_t object_count, object_room;
    // Numbers that the compositor has given back.
    u32 *unused;
    size_t unused_count, unused_room;
} WaylandConnection;

// The compositor that $WAYLAND_DISPLAY names.
bool connection_open(Err *err);
void connection_close(void);
// Sends what is waiting and waits for something to arrive.
bool connection_wait(int timeout_ms);

// ---- writing a request: begin, the arguments, end

void request_begin(u32 object, u32 opcode);
void request_put(u32 word);
void request_put_string(const char *s);
// It goes along with the message and stays ours to close.
void request_put_fd(int fd);
void request_end(void);

// A request of words alone.
void request_words(u32 object, u32 opcode, const u32 *words, size_t count);
#define request(object, opcode, ...)                                       \
    request_words((object), (opcode), (const u32[]){0, ##__VA_ARGS__} + 1, \
                  sizeof((const u32[]){0, ##__VA_ARGS__}) / sizeof(u32) - 1)

// ---- reading an event: next, then its arguments in order

typedef struct {
    u32 object, opcode;
    WaylandInterface interface;
    const u8 *at, *end;
} WaylandEvent;
// The next event that has arrived. Valid until the next call.
bool event_next(WaylandEvent *e);
// Each gives 0 or "" when the message is too short.
u32 event_uint(WaylandEvent *e);
static inline i32 event_int(WaylandEvent *e) {
    return (i32)event_uint(e);
}
static inline double event_fixed(WaylandEvent *e) {
    return event_int(e) / 256.0;
}
const char *event_string(WaylandEvent *e);
Bytes event_array(WaylandEvent *e);
// The descriptor that came with an event, ours to close, or -1. Every one that comes has to be
// taken, or the next event would get the wrong one.
int event_take_fd(void);

// ---- the opcodes of events

enum { WL_DISPLAY_ERROR = 0, WL_DISPLAY_DELETE_ID = 1 };
enum { WL_REGISTRY_GLOBAL = 0, WL_REGISTRY_GLOBAL_REMOVE = 1 };
enum { WL_OUTPUT_MODE = 1, WL_OUTPUT_DONE = 2, WL_OUTPUT_SCALE = 3 };
enum { WL_SURFACE_ENTER = 0, WL_SURFACE_LEAVE = 1, WL_SURFACE_PREFERRED_BUFFER_SCALE = 2 };
enum { WL_SEAT_CAPABILITIES = 0 };
enum {
    WL_POINTER_ENTER = 0,
    WL_POINTER_LEAVE = 1,
    WL_POINTER_MOTION = 2,
    WL_POINTER_BUTTON = 3,
    WL_POINTER_AXIS = 4,
    WL_POINTER_FRAME = 5,
    WL_POINTER_AXIS_DISCRETE = 8,
    WL_POINTER_AXIS_VALUE120 = 9,
};
enum {
    WL_KEYBOARD_KEYMAP = 0,
    WL_KEYBOARD_ENTER = 1,
    WL_KEYBOARD_LEAVE = 2,
    WL_KEYBOARD_KEY = 3,
    WL_KEYBOARD_MODIFIERS = 4,
    WL_KEYBOARD_REPEAT_INFO = 5,
};
enum {
    WL_DATA_DEVICE_DATA_OFFER = 0,
    WL_DATA_DEVICE_LEAVE = 2,
    WL_DATA_DEVICE_DROP = 4,
    WL_DATA_DEVICE_SELECTION = 5,
};
enum { WL_DATA_SOURCE_SEND = 1, WL_DATA_SOURCE_CANCELLED = 2 };
enum { WL_DATA_OFFER_OFFER = 0 };
enum { XDG_WM_BASE_PING = 0 };
enum { XDG_TOPLEVEL_CONFIGURE = 0, XDG_TOPLEVEL_CLOSE = 1 };
