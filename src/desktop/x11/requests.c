// Puts the core protocol's requests into words. See requests.h.
#include "requests.h"
#include "x11.h"
#include <string.h>

enum {
    X_CREATE_WINDOW = 1,
    X_CHANGE_WINDOW_ATTRIBUTES = 2,
    X_DESTROY_WINDOW = 4,
    X_MAP_WINDOW = 8,
    X_UNMAP_WINDOW = 10,
    X_CONFIGURE_WINDOW = 12,
    X_INTERN_ATOM = 16,
    X_CHANGE_PROPERTY = 18,
    X_GET_PROPERTY = 20,
    X_SET_SELECTION_OWNER = 22,
    X_GET_SELECTION_OWNER = 23,
    X_CONVERT_SELECTION = 24,
    X_SEND_EVENT = 25,
    X_UNGRAB_POINTER = 27,
    X_GRAB_KEY = 33,
    X_UNGRAB_KEY = 34,
    X_TRANSLATE_COORDINATES = 40,
    X_GET_INPUT_FOCUS = 43,
    X_OPEN_FONT = 45,
    X_CREATE_PIXMAP = 53,
    X_FREE_PIXMAP = 54,
    X_CREATE_GC = 55,
    X_FREE_GC = 60,
    X_PUT_IMAGE = 72,
    X_CREATE_COLORMAP = 78,
    X_FREE_COLORMAP = 79,
    X_CREATE_GLYPH_CURSOR = 94,
    X_FREE_CURSOR = 95,
    X_QUERY_EXTENSION = 98,
};

enum { CURRENT_TIME = 0 };

u32 x_ping(void) {
    return x_call(X_GET_INPUT_FOCUS, 0);
}

// ---- atoms and extensions

static u32 send_intern_atom(const char *name) {
    enum { CREATE_IF_MISSING = 0 };
    size_t len = strlen(name);
    return x_send(X_INTERN_ATOM, CREATE_IF_MISSING, X_WORDS((u32)len), name, len);
}

static u32 receive_intern_atom(u32 request) {
    const struct {
        X_REPLY_HEADER;
        u32 atom;
    } *reply = x_reply(request, sizeof *reply, NULL);
    return reply ? reply->atom : 0;
}

void x_intern_atoms(const char *const *names, size_t count, u32 *atoms) {
    // All questions first, so that the array holds the requests' numbers in the meantime.
    for (size_t i = 0; i < count; i++)
        atoms[i] = send_intern_atom(names[i]);
    for (size_t i = 0; i < count; i++)
        atoms[i] = receive_intern_atom(atoms[i]);
}

XExtension x_query_extension(const char *name) {
    size_t len = strlen(name);
    u32 request = x_send(X_QUERY_EXTENSION, 0, X_WORDS((u32)len), name, len);
    const struct {
        X_REPLY_HEADER;
        u8 present, major_opcode, first_event, first_error;
    } *reply = x_reply(request, sizeof *reply, NULL);
    if (!reply || !reply->present) return (XExtension){0};
    return (XExtension){.major = reply->major_opcode, .first_event = reply->first_event};
}

// ---- windows

// Attributes of a window. Their values follow the mask in the order of the bits.
enum {
    ATTRIBUTE_BORDER_PIXEL = 1 << 3,
    ATTRIBUTE_BIT_GRAVITY = 1 << 4,
    ATTRIBUTE_EVENT_MASK = 1 << 11,
    ATTRIBUTE_COLORMAP = 1 << 13,
    ATTRIBUTE_CURSOR = 1 << 14,
};
enum { CLASS_INPUT_OUTPUT = 1, CLASS_INPUT_ONLY = 2 };

u32 x_create_window(u32 parent, const XWindowAttributes *a) {
    enum { BORDER_WIDTH = 0, BORDER_PIXEL = 0 };
    // What is drawn stays at the top left when the size changes.
    enum { GRAVITY_NORTH_WEST = 1 };
    u32 window = x_new_id();
    x_call(X_CREATE_WINDOW, (u8)a->depth, window, parent, x_pair(a->x, a->y),
           x_pair(a->width, a->height), x_pair(BORDER_WIDTH, CLASS_INPUT_OUTPUT), a->visual,
           ATTRIBUTE_BORDER_PIXEL | ATTRIBUTE_BIT_GRAVITY | ATTRIBUTE_EVENT_MASK
               | ATTRIBUTE_COLORMAP,
           BORDER_PIXEL, GRAVITY_NORTH_WEST, a->event_mask, a->colormap);
    return window;
}

u32 x_create_input_only_window(u32 parent, u32 event_mask) {
    enum { DEPTH = 0, SAME_VISUAL = 0 };
    u32 window = x_new_id();
    x_call(X_CREATE_WINDOW, DEPTH, window, parent, x_pair(0, 0), x_pair(1, 1),
           x_pair(0, CLASS_INPUT_ONLY), SAME_VISUAL, ATTRIBUTE_EVENT_MASK, event_mask);
    return window;
}

void x_destroy_window(u32 window) {
    x_call(X_DESTROY_WINDOW, 0, window);
}

void x_select_input(u32 window, u32 event_mask) {
    x_call(X_CHANGE_WINDOW_ATTRIBUTES, 0, window, ATTRIBUTE_EVENT_MASK, event_mask);
}

void x_define_cursor(u32 window, u32 cursor) {
    x_call(X_CHANGE_WINDOW_ATTRIBUTES, 0, window, ATTRIBUTE_CURSOR, cursor);
}

void x_map_window(u32 window) {
    x_call(X_MAP_WINDOW, 0, window);
}

void x_unmap_window(u32 window) {
    x_call(X_UNMAP_WINDOW, 0, window);
}

enum { CONFIGURE_X = 1, CONFIGURE_Y = 2, CONFIGURE_WIDTH = 4, CONFIGURE_HEIGHT = 8 };

void x_move_window(u32 window, int x, int y) {
    x_call(X_CONFIGURE_WINDOW, 0, window, CONFIGURE_X | CONFIGURE_Y, (u32)x, (u32)y);
}

void x_resize_window(u32 window, int width, int height) {
    x_call(X_CONFIGURE_WINDOW, 0, window, CONFIGURE_WIDTH | CONFIGURE_HEIGHT, (u32)width,
           (u32)height);
}

bool x_translate_origin(u32 source, u32 destination, int *x, int *y) {
    u32 request = x_call(X_TRANSLATE_COORDINATES, 0, source, destination, x_pair(0, 0));
    const struct {
        X_REPLY_HEADER;
        u32 child;
        i16 dst_x, dst_y;
    } *reply = x_reply(request, sizeof *reply, NULL);
    if (!reply) return false;
    *x = reply->dst_x;
    *y = reply->dst_y;
    return true;
}

// ---- properties

XProperty x_get_property(u32 window, u32 property, bool delete) {
    enum { ANY_TYPE = 0, OFFSET = 0, MOST_WORDS = 32 * 1024 * 1024 };
    u32 request = x_call(X_GET_PROPERTY, delete, window, property, ANY_TYPE, OFFSET, MOST_WORDS);
    size_t len;
    const struct {
        X_REPLY_HEADER;
        u32 type, bytes_after, value_len;
        u8 unused[12], value[];
    } *reply = x_reply(request, sizeof *reply, &len);
    if (!reply || !reply->type) return (XProperty){0};
    // The reply's detail is the format: value_len counts items of that many bits.
    size_t bytes = (size_t)reply->value_len * (reply->detail / 8);
    return (XProperty){.data = reply->value,
                       .len = MIN(bytes, len - sizeof *reply),
                       .type = reply->type,
                       .format = reply->detail};
}

enum { MODE_REPLACE = 0 };

void x_change_property_text(u32 window, u32 property, u32 type, const char *text, size_t len) {
    x_send(X_CHANGE_PROPERTY, MODE_REPLACE, X_WORDS(window, property, type, 8, (u32)len), text,
           len);
}

void x_change_property_words(u32 window, u32 property, u32 type, const u32 *words, size_t count) {
    x_send(X_CHANGE_PROPERTY, MODE_REPLACE, X_WORDS(window, property, type, 32, (u32)count), words,
           count * 4);
}

// ---- selections

void x_set_selection_owner(u32 owner, u32 selection) {
    x_call(X_SET_SELECTION_OWNER, 0, owner, selection, CURRENT_TIME);
}

u32 x_get_selection_owner(u32 selection) {
    const struct {
        X_REPLY_HEADER;
        u32 owner;
    } *reply = x_reply(x_call(X_GET_SELECTION_OWNER, 0, selection), sizeof *reply, NULL);
    return reply ? reply->owner : 0;
}

void x_convert_selection(u32 requestor, u32 selection, u32 target, u32 property, u32 time) {
    x_call(X_CONVERT_SELECTION, 0, requestor, selection, target, property, time);
}

// ---- messages and input

void x_send_event(u32 destination, u32 event_mask, const void *event) {
    enum { PROPAGATE = 0 };
    x_send(X_SEND_EVENT, PROPAGATE, X_WORDS(destination, event_mask), event, X_PACKET);
}

void x_ungrab_pointer(void) {
    x_call(X_UNGRAB_POINTER, 0, CURRENT_TIME);
}

u32 x_grab_key(u32 window, u16 modifiers, u8 key) {
    // The rest of the input goes on while the key is down.
    enum { OWNER_EVENTS = 0, ASYNCHRONOUS = 1 };
    return x_call(X_GRAB_KEY, OWNER_EVENTS, window, x_pair(modifiers, key | ASYNCHRONOUS << 8),
                  ASYNCHRONOUS);
}

u32 x_ungrab_key(u32 window, u16 modifiers, u8 key) {
    return x_call(X_UNGRAB_KEY, key, window, modifiers);
}

// ---- drawing

u32 x_create_pixmap(int depth, u32 drawable, int width, int height) {
    u32 pixmap = x_new_id();
    x_call(X_CREATE_PIXMAP, (u8)depth, pixmap, drawable, x_pair(width, height));
    return pixmap;
}

void x_free_pixmap(u32 pixmap) {
    x_call(X_FREE_PIXMAP, 0, pixmap);
}

u32 x_create_gc(u32 drawable) {
    enum { NO_VALUES = 0 };
    u32 gc = x_new_id();
    x_call(X_CREATE_GC, 0, gc, drawable, NO_VALUES);
    return gc;
}

void x_free_gc(u32 gc) {
    x_call(X_FREE_GC, 0, gc);
}

u32 x_create_colormap(u32 window, u32 visual) {
    enum { ALLOCATE_NONE = 0 };
    u32 colormap = x_new_id();
    x_call(X_CREATE_COLORMAP, ALLOCATE_NONE, colormap, window, visual);
    return colormap;
}

void x_free_colormap(u32 colormap) {
    x_call(X_FREE_COLORMAP, 0, colormap);
}

void x_put_image(const XImagePlace *p, const u32 *pixels) {
    x_send(X_PUT_IMAGE, X_Z_PIXMAP,
           X_WORDS(p->drawable, p->gc, x_pair(p->width, p->height), x_pair(p->x, p->y),
                   (u32)p->depth << 8),
           pixels, (size_t)p->width * (size_t)p->height * 4);
}

// ---- cursors

u32 x_open_font(const char *name) {
    size_t len = strlen(name);
    u32 font = x_new_id();
    x_send(X_OPEN_FONT, 0, X_WORDS(font, (u32)len), name, len);
    return font;
}

u32 x_create_glyph_cursor(u32 font, u16 character) {
    // The shape is black and the mask white, each as red, green and blue.
    enum { BLACK = 0, WHITE = 0xFFFF };
    u32 cursor = x_new_id();
    x_call(X_CREATE_GLYPH_CURSOR, 0, cursor, font, font, x_pair(character, character + 1),
           x_pair(BLACK, BLACK), x_pair(BLACK, WHITE), x_pair(WHITE, WHITE));
    return cursor;
}

void x_free_cursor(u32 cursor) {
    x_call(X_FREE_CURSOR, 0, cursor);
}
