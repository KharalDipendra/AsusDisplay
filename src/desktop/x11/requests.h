// The requests of the X11 core protocol that we use, with the names and fields that the protocol
// documents give them. Those that ask something wait for the answer.
#pragma once
#include "protocol.h"
#include "base/types.h"

// ---- atoms: numbers that stand for names

// Those that every server knows from the start.
enum {
    ATOM_ATOM = 4,
    ATOM_CARDINAL = 6,
    ATOM_INTEGER = 19,
    ATOM_RESOURCE_MANAGER = 23,
    ATOM_STRING = 31,
    ATOM_WM_HINTS = 35,
    ATOM_WM_CLIENT_MACHINE = 36,
    ATOM_WM_NAME = 39,
    ATOM_WM_NORMAL_HINTS = 40,
    ATOM_WM_SIZE_HINTS = 41,
    ATOM_WM_CLASS = 67,
};
// Asks for all of them in one round trip. An atom is 0 where the server had no answer.
void x_intern_atoms(const char *const *names, size_t count, u32 *atoms);

// ---- extensions

typedef struct {
    // The opcode of its requests, 0 when the server lacks the extension.
    u8 major;
    // The type of its first event.
    u8 first_event;
} XExtension;
XExtension x_query_extension(const char *name);

// ---- windows

// Which events a window's owner wants to hear of.
enum {
    WANT_KEYS = 1 << 0 | 1 << 1,
    WANT_BUTTONS = 1 << 2 | 1 << 3,
    WANT_CROSSING = 1 << 4 | 1 << 5,
    WANT_MOTION = 1 << 6,
    WANT_EXPOSURE = 1 << 15,
    WANT_STRUCTURE = 1 << 17,
    WANT_SUBSTRUCTURE = 1 << 19 | 1 << 20,
    WANT_FOCUS = 1 << 21,
    WANT_PROPERTIES = 1 << 22,
};

typedef struct {
    int depth;
    u32 visual, colormap;
    int x, y, width, height;
    u32 event_mask;
} XWindowAttributes;
u32 x_create_window(u32 parent, const XWindowAttributes *attributes);
// A window that can't be seen, to receive messages with.
u32 x_create_input_only_window(u32 parent, u32 event_mask);
void x_destroy_window(u32 window);
void x_select_input(u32 window, u32 event_mask);
void x_define_cursor(u32 window, u32 cursor);
void x_map_window(u32 window);
void x_unmap_window(u32 window);
void x_move_window(u32 window, int x, int y);
void x_resize_window(u32 window, int width, int height);
// Where the point 0, 0 of `source` is in `destination`.
bool x_translate_origin(u32 source, u32 destination, int *x, int *y);

// ---- properties: named data that a window carries

typedef struct {
    // NULL when the window has no such property.
    const u8 *data;
    // In bytes.
    size_t len;
    u32 type;
    // The size of an item in bits.
    int format;
} XProperty;
// All of it. Valid until the next x_reply(). `delete` removes it once it has been read.
XProperty x_get_property(u32 window, u32 property, bool delete);
void x_change_property_text(u32 window, u32 property, u32 type, const char *text, size_t len);
void x_change_property_words(u32 window, u32 property, u32 type, const u32 *words, size_t count);

// ---- selections: who holds what the person copied last

void x_set_selection_owner(u32 owner, u32 selection);
// 0 when there is none.
u32 x_get_selection_owner(u32 selection);
// Asks the owner to put the selection into a property of our window.
void x_convert_selection(u32 requestor, u32 selection, u32 target, u32 property, u32 time);

// ---- messages to other clients

// Whoever chose one of `event_mask` on `destination` gets it; with 0 the client that made the
// window.
void x_send_event(u32 destination, u32 event_mask, const void *event);

// ---- input

void x_ungrab_pointer(void);
// From then on we get this key wherever it is pressed. Returns the request's number, because it
// fails when another client has the key.
u32 x_grab_key(u32 window, u16 modifiers, u8 key);
u32 x_ungrab_key(u32 window, u16 modifiers, u8 key);

// ---- drawing

u32 x_create_pixmap(int depth, u32 drawable, int width, int height);
void x_free_pixmap(u32 pixmap);
u32 x_create_gc(u32 drawable);
void x_free_gc(u32 gc);
u32 x_create_colormap(u32 window, u32 visual);
void x_free_colormap(u32 colormap);

// How the pixels of an image lie: whole ones, one after the other.
enum { X_Z_PIXMAP = 2 };
typedef struct {
    u32 drawable, gc;
    int depth, x, y, width, height;
} XImagePlace;
void x_put_image(const XImagePlace *place, const u32 *pixels);
// What x_put_image() needs besides the pixels, in bytes.
enum { X_IMAGE_OVERHEAD = 64 };

// ---- cursors

u32 x_open_font(const char *name);
// Black on white. The mask is the character after the shape.
u32 x_create_glyph_cursor(u32 font, u16 character);
void x_free_cursor(u32 cursor);
