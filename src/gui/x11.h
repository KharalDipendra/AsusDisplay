// A small X11 client: it writes requests to the display server's socket and reads replies and events back.
//
// A request is an opcode, one byte of detail and a list of 32-bit words, just as the protocol documents lay them out.
// Requests are buffered; x11_flush() or anything that waits sends them. Only for little-endian machines, which is all we run on.
// The connection belongs to one thread. Another part of the program that needs its own can open a second one.
#pragma once
#include "../base/base.h"

typedef struct { u8 *ptr; size_t start, end, cap; } X11Bytes;     // a queue of bytes: data is ptr[start..end]
typedef struct { u8 major, event, error; } X11Extension;          // request opcode, first event code, first error code

typedef struct {
    int fd;                                                       // -1 when closed. Poll it for reading, after x11_flush()
    bool dead;                                                    // the server hung up; every call is harmless from then on
    bool local;                                                   // a Unix socket, so shared memory and file descriptors may work
    u32 root, root_visual, root_colormap;
    int root_depth, root_width, root_height, screen;
    u32 argb_visual;                                              // 32-bit visual with alpha, or 0
    u32 rgb_visual;                                               // 24-bit visual with 8 bits a colour, or 0
    u8 min_keycode, max_keycode;
    size_t max_request;                                           // bytes
    // Private from here on.
    u32 id_base, id_mask, id_count;
    u32 sent, seen;                                               // number of the last request sent, and of the last one known done
    u32 error_seq;
    u8 error_code;
    int out_fd;                                                   // travels with the next flush
    size_t out_len;
    X11Bytes in, held, reply, event;
    u8 out[16 * 1024];
} X11;

bool x11_open(X11 *x, Err *err);                                  // the display in $DISPLAY
void x11_close(X11 *x);
u32 x11_new_id(X11 *x);

// Queues a request and returns its number. `data` follows the words and is padded.
u32 x11_send(X11 *x, u8 opcode, u8 detail, const u32 *words, size_t count, const void *data, size_t len);
#define X11_WORDS(...) (const u32[]){__VA_ARGS__}, sizeof((const u32[]){__VA_ARGS__}) / sizeof(u32)
#define x11_call(x, opcode, detail, ...) x11_send((x), (opcode), (detail), X11_WORDS(__VA_ARGS__), NULL, 0)
static inline u32 x11_pair(int low, int high) { return (u32)(u16)low | (u32)(u16)high << 16; }
void x11_send_fd(X11 *x, int fd);                                 // hands `fd` over with the request queued just before; does not close it
void x11_flush(X11 *x);

// Waits for the reply to a request. NULL when the server answered with an error. Valid until the next x11_reply().
const u8 *x11_reply(X11 *x, u32 request, size_t *len);
bool x11_succeeded(X11 *x, u32 first);                            // waits, then false if this request or one sent after it failed
void x11_wait_done(X11 *x, u32 request);                          // waits until the server has dealt with it; needs a later reply on its way
u32 x11_ping(X11 *x);                                             // asks for an empty reply, so that x11_wait_done() has something to see
// The next event, 32 bytes or more, without waiting for one. NULL when there is none. Valid until the next call.
const u8 *x11_next_event(X11 *x, size_t *len);

bool x11_extension(X11 *x, const char *name, X11Extension *out);
typedef struct { const u8 *data; size_t len; u32 type; int format; } X11Property;  // len in bytes; data NULL when missing
X11Property x11_get_property(X11 *x, u32 window, u32 property, bool remove);       // valid until the next reply
void x11_set_property(X11 *x, u32 window, u32 property, u32 type, int format, const void *data, size_t count);
void x11_set_words(X11 *x, u32 window, u32 property, u32 type, const u32 *words, size_t count);

static inline u16 get16(const u8 *p) { u16 v; memcpy(&v, p, 2); return v; }
static inline u32 get32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }

// Atoms that every server knows from the start.
enum { ATOM_ATOM = 4, ATOM_CARDINAL = 6, ATOM_RESOURCE_MANAGER = 23, ATOM_STRING = 31, ATOM_WM_HINTS = 35,
       ATOM_WM_CLIENT_MACHINE = 36, ATOM_WM_NAME = 39, ATOM_WM_NORMAL_HINTS = 40, ATOM_WM_SIZE_HINTS = 41, ATOM_WM_CLASS = 67 };

enum {
    X_CREATE_WINDOW = 1, X_CHANGE_WINDOW = 2, X_DESTROY_WINDOW = 4, X_MAP_WINDOW = 8, X_UNMAP_WINDOW = 10, X_CONFIGURE_WINDOW = 12,
    X_INTERN_ATOM = 16, X_CHANGE_PROPERTY = 18, X_GET_PROPERTY = 20, X_SET_SELECTION_OWNER = 22,
    X_GET_SELECTION_OWNER = 23, X_CONVERT_SELECTION = 24, X_SEND_EVENT = 25, X_UNGRAB_POINTER = 27, X_GRAB_KEY = 33, X_UNGRAB_KEY = 34,
    X_GET_INPUT_FOCUS = 43, X_OPEN_FONT = 45, X_CREATE_PIXMAP = 53, X_FREE_PIXMAP = 54, X_CREATE_GC = 55, X_FREE_GC = 60,
    X_PUT_IMAGE = 72, X_CREATE_COLORMAP = 78, X_CREATE_GLYPH_CURSOR = 94, X_FREE_CURSOR = 95, X_QUERY_EXTENSION = 98,
};
enum {
    X_ERROR = 0, X_REPLY = 1, X_KEY_PRESS = 2, X_KEY_RELEASE, X_BUTTON_PRESS, X_BUTTON_RELEASE, X_MOTION, X_ENTER, X_LEAVE, X_FOCUS_IN,
    X_FOCUS_OUT, X_KEYMAP_NOTIFY, X_EXPOSE, X_UNMAP_NOTIFY = 18, X_CONFIGURE_NOTIFY = 22, X_PROPERTY_NOTIFY = 28,
    X_SELECTION_CLEAR, X_SELECTION_REQUEST, X_SELECTION_NOTIFY, X_CLIENT_MESSAGE = 33, X_GENERIC_EVENT = 35,
};
enum { X_ATTRIBUTE_EVENTS = 1 << 11 };                            // of X_CREATE_WINDOW and X_CHANGE_WINDOW: which events to send
enum {
    X_WANT_KEYS = 1 << 0 | 1 << 1, X_WANT_BUTTONS = 1 << 2 | 1 << 3, X_WANT_CROSSING = 1 << 4 | 1 << 5, X_WANT_MOTION = 1 << 6,
    X_WANT_EXPOSURE = 1 << 15, X_WANT_STRUCTURE = 1 << 17, X_WANT_MANAGER = 1 << 19 | 1 << 20, X_WANT_FOCUS = 1 << 21, X_WANT_PROPERTY = 1 << 22,
};
enum { X_Z_PIXMAP = 2 };                                          // of X_PUT_IMAGE: whole pixels one after the other
