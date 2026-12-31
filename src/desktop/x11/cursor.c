// Mouse pointers for the X server: from the user's cursor theme, or the server's built-in cursor
// font when the theme lacks one.
#include "base/arena.h"
#include "desktop/desktop_linux.h"

// ---- X cursors

enum {
    RENDER_QUERY_VERSION = 0,
    RENDER_QUERY_FORMATS = 1,
    RENDER_CREATE_PICTURE = 4,
    RENDER_FREE_PICTURE = 7,
    RENDER_CREATE_CURSOR = 27
};

// The picture format with 8 bits each of alpha, red, green and blue.
static u32 argb_format(void) {
    enum { DIRECT = 1, HEADER = 32, FORMAT = 28 };
    X11 *x = &desktop.x;
    if (desktop.argb_format || !desktop.render.major) return desktop.argb_format;
    x11_call(x, desktop.render.major, RENDER_QUERY_VERSION, 0, 11);
    size_t len;
    const u8 *r = x11_reply(x, x11_call(x, desktop.render.major, RENDER_QUERY_FORMATS), &len);
    if (!r) return 0;
    size_t count = MIN((size_t)get32(r + 8), (len - HEADER) / FORMAT);
    for (size_t i = 0; i < count && !desktop.argb_format; i++) {
        const u8 *f = r + HEADER + i * FORMAT;
        bool match = f[4] == DIRECT && f[5] == 32 && get16(f + 8) == 16 && get16(f + 10) == 0xFF
                     && get16(f + 20) == 24 && get16(f + 22) == 0xFF;
        if (match) desktop.argb_format = get32(f);
    }
    return desktop.argb_format;
}

static u32 cursor_from_image(const CursorImage *image) {
    X11 *x = &desktop.x;
    u32 format = argb_format();
    size_t bytes = (size_t)image->width * (size_t)image->height * 4;
    if (!format || bytes + 64 > x->max_request) return 0;
    u32 pixmap = x11_new_id(x), gc = x11_new_id(x), picture = x11_new_id(x), cursor = x11_new_id(x),
        size = x11_pair(image->width, image->height);
    x11_call(x, X_CREATE_PIXMAP, 32, pixmap, x->root, size);
    x11_call(x, X_CREATE_GC, 0, gc, pixmap, 0);
    x11_send(x, X_PUT_IMAGE, X_Z_PIXMAP, X11_WORDS(pixmap, gc, size, 0, 32 << 8), image->pixels,
             bytes);
    x11_call(x, desktop.render.major, RENDER_CREATE_PICTURE, picture, pixmap, format, 0);
    x11_call(x, desktop.render.major, RENDER_CREATE_CURSOR, cursor, picture,
             x11_pair(image->hot_x, image->hot_y));
    x11_call(x, desktop.render.major, RENDER_FREE_PICTURE, picture);
    x11_call(x, X_FREE_GC, 0, gc);
    x11_call(x, X_FREE_PIXMAP, 0, pixmap);
    return cursor;
}

static u32 cursor_from_font(Cursor c) {
    static const u8 glyphs[CURSOR_COUNT] = {
        [CURSOR_ARROW] = 68,       [CURSOR_HAND] = 60,      [CURSOR_TEXT] = 152,
        [CURSOR_RESIZE_H] = 108,   [CURSOR_RESIZE_V] = 116, [CURSOR_RESIZE_NWSE] = 14,
        [CURSOR_RESIZE_NESW] = 12, [CURSOR_MOVE] = 52,      [CURSOR_FORBIDDEN] = 0,
    };
    X11 *x = &desktop.x;
    u16 glyph = glyphs[c];
    if (!desktop.cursor_font) {
        desktop.cursor_font = x11_new_id(x);
        x11_send(x, X_OPEN_FONT, 0, X11_WORDS(desktop.cursor_font, 6), "cursor", 6);
    }
    u32 cursor = x11_new_id(x), font = desktop.cursor_font;
    x11_call(x, X_CREATE_GLYPH_CURSOR, 0, cursor, font, font, x11_pair(glyph, glyph + 1), 0,
             x11_pair(0, 0xFFFF), 0xFFFFFFFF); // black on white
    return cursor;
}

u32 x_cursor_make(Cursor c) {
    Arena a = {0};
    CursorImage image;
    u32 cursor = 0;
    if (cursor_load(&a, c, desktop.settings.cursor_theme, desktop.settings.cursor_size, &image))
        cursor = cursor_from_image(&image);
    arena_release(&a);
    return cursor ? cursor : cursor_from_font(c);
}
