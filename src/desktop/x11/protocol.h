// The X11 protocol as it goes over the socket. docs: "X Window System Protocol", X.Org.
//
// A client sends requests, which the server numbers from 1 in the order they come. A request is an
// opcode, one byte of detail and a list of 32-bit words. The server sends back three kinds of
// packets of 32 bytes or more: a reply to a request that asks something, an error, and events.
// Requests wait in a buffer until x_flush(), or until anything here waits for an answer.
#pragma once
#include "base/error.h"
#include "../memory_linux.h"

// ---- the connection

typedef struct {
    // -1 when closed.
    int fd;
    // The server hung up; every call is harmless from then on.
    bool dead;
    // A socket on this machine, so shared memory and file descriptors may work.
    bool local;
    // The server accepts no longer request, in bytes.
    size_t max_request;
    // The numbers that this client may give to its windows and other resources.
    u32 id_base, id_mask, id_count;
    // The number of the last request sent, and of the last one known done.
    u32 sent, seen;
    // The request that the last error was about.
    u32 failed;
    // Travels with the next flush, -1 for none.
    int fd_to_send;
    ByteQueue in, held_events, reply, event;
    size_t out_len;
    u8 out[16 * 1024];
} XConnection;

// The display that $DISPLAY names; open.c.
bool x_open(Err *err);
void x_close(void);
// Reads what has arrived into `in`. With `wait` it blocks until there is something. `wanted` only
// says how much to make room for.
bool x_receive(size_t wanted, bool wait);

// ---- sending

// Queues a request and returns its number. `data` follows the words and is padded.
u32 x_send(u8 opcode, u8 detail, const u32 *words, size_t count, const void *data, size_t len);
// A list of words for x_send().
#define X_WORDS(...) (const u32[]){__VA_ARGS__}, sizeof((const u32[]){__VA_ARGS__}) / sizeof(u32)
// A request of words alone.
#define x_call(opcode, detail, ...) x_send((opcode), (detail), X_WORDS(__VA_ARGS__), NULL, 0)
// Two 16-bit fields in one word, the first one first.
static inline u32 x_pair(int first, int second) {
    return (u32)(u16)first | (u32)(u16)second << 16;
}
// Hands `fd` over with the request queued just before; does not close it.
void x_send_fd(int fd);
void x_flush(void);
// A number for a new resource.
u32 x_new_id(void);

// ---- waiting for the server

// Waits for the reply to a request, which starts with a struct of `size` bytes. NULL when the
// server answered with an error or with less. Valid until the next x_reply(). `len` may be NULL.
const void *x_reply(u32 request, size_t size, size_t *len);
// Waits, then false if this request or one sent after it failed.
bool x_succeeded(u32 first);
// Asks for an empty reply. When it is there, the server has dealt with everything sent before.
u32 x_ping(void);
// Waits until the server has dealt with the request; needs a later reply on its way.
void x_wait_done(u32 request);

// ---- replies

// Every reply starts with this; `length` counts the words after the first 32 bytes.
#define X_REPLY_HEADER      \
    u8 packet_type, detail; \
    u16 sequence;           \
    u32 length
enum { X_PACKET = 32 };

// ---- events

enum {
    X_ERROR = 0,
    X_REPLY = 1,
    X_KEY_PRESS = 2,
    X_KEY_RELEASE = 3,
    X_BUTTON_PRESS = 4,
    X_BUTTON_RELEASE = 5,
    X_MOTION_NOTIFY = 6,
    X_ENTER_NOTIFY = 7,
    X_LEAVE_NOTIFY = 8,
    X_FOCUS_IN = 9,
    X_FOCUS_OUT = 10,
    X_KEYMAP_NOTIFY = 11,
    X_EXPOSE = 12,
    X_UNMAP_NOTIFY = 18,
    X_CONFIGURE_NOTIFY = 22,
    X_PROPERTY_NOTIFY = 28,
    X_SELECTION_CLEAR = 29,
    X_SELECTION_REQUEST = 30,
    X_SELECTION_NOTIFY = 31,
    X_CLIENT_MESSAGE = 33,
    X_GENERIC_EVENT = 35,
};
// Set in the type of an event that another client sent.
enum { X_SENT_BY_CLIENT = 0x80 };

// Keys, buttons and the pointer's movements. `detail` is the keycode or the button; `state` holds
// the modifiers before the event and, for keys, the layout in use. root_x and root_y count from the
// screen's top left, event_x and event_y from the window's.
typedef struct {
    u8 type, detail;
    u16 sequence;
    u32 time, root, event, child;
    i16 root_x, root_y, event_x, event_y;
    u16 state;
    u8 same_screen, unused;
} XInputEvent;

typedef struct {
    u8 type, detail;
    u16 sequence;
    u32 time, root, event, child;
    i16 root_x, root_y, event_x, event_y;
    u16 state;
    u8 mode, same_screen_focus;
} XCrossingEvent;

typedef struct {
    u8 type, detail;
    u16 sequence;
    u32 event;
    u8 mode, unused[23];
} XFocusEvent;

typedef struct {
    u8 type, unused;
    u16 sequence;
    u32 window;
    u16 x, y, width, height, count, unused2[7];
} XExposeEvent;

typedef struct {
    u8 type, unused;
    u16 sequence;
    u32 event, window;
    u8 from_configure, unused2[19];
} XUnmapEvent;

typedef struct {
    u8 type, unused;
    u16 sequence;
    u32 event, window, above_sibling;
    i16 x, y;
    u16 width, height, border_width;
    u8 override_redirect, unused2[5];
} XConfigureEvent;

typedef struct {
    u8 type, unused;
    u16 sequence;
    u32 window, atom, time;
    u8 state, unused2[15];
} XPropertyEvent;

typedef struct {
    u8 type, unused;
    u16 sequence;
    u32 time, owner, requestor, selection, target, property;
    u8 unused2[4];
} XSelectionRequestEvent;

typedef struct {
    u8 type, unused;
    u16 sequence;
    u32 time, requestor, selection, target, property;
    u8 unused2[8];
} XSelectionEvent;

typedef struct {
    u8 type, format;
    u16 sequence;
    u32 window, message_type;
    union {
        u32 l[5];
        char b[20];
    } data;
} XClientMessageEvent;

// Extensions send events of any length in this form.
typedef struct {
    u8 type, extension;
    u16 sequence;
    u32 length;
    u16 evtype;
} XGenericEvent;

typedef union {
    u8 type;
    XInputEvent input;
    XCrossingEvent crossing;
    XFocusEvent focus;
    XExposeEvent expose;
    XUnmapEvent unmap;
    XConfigureEvent configure;
    XPropertyEvent property;
    XSelectionRequestEvent selection_request;
    XSelectionEvent selection;
    XClientMessageEvent client_message;
    XGenericEvent generic;
} XEvent;
_Static_assert(sizeof(XEvent) == X_PACKET, "events are read as they come from the socket");

// Without the mark for events sent by other clients: a window manager's count like the server's.
static inline int x_event_type(const XEvent *e) {
    return e->type & ~X_SENT_BY_CLIENT;
}
// The next event without waiting for one, NULL when there is none. Valid until the next call. `len`
// is what it has in bytes, X_PACKET or more.
const XEvent *x_next_event(size_t *len);
