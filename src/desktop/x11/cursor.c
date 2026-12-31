// The pointer's shape: from the person's cursor theme, or from the server's built-in font when the
// theme lacks one.
#include "base/arena.h"
#include "../cursor_theme.h"
#include "x11.h"

// ---- the RENDER extension, which makes a cursor of a picture with transparency

typedef struct {
    u32 id;
    u8 type, depth;
    u16 unused;
    // Where each part of a pixel starts, and which bits it has.
    u16 red_shift, red_mask, green_shift, green_mask, blue_shift, blue_mask;
    u16 alpha_shift, alpha_mask;
    u32 colormap;
} RenderPictFormat;

static bool is_argb(const RenderPictFormat *f) {
    enum { TYPE_DIRECT = 1 };
    return f->type == TYPE_DIRECT && f->depth == 32 && f->red_shift == 16 && f->red_mask == 0xFF
           && f->alpha_shift == 24 && f->alpha_mask == 0xFF;
}

static u32 render_find_argb_format(void) {
    enum { RENDER_QUERY_VERSION = 0, RENDER_QUERY_PICT_FORMATS = 1 };
    u8 render = x11.extensions.render.major;
    x_call(render, RENDER_QUERY_VERSION, 0, 11);
    size_t len;
    const struct {
        X_REPLY_HEADER;
        u32 num_formats;
        u8 unused[20];
        RenderPictFormat formats[];
    } *reply = x_reply(x_call(render, RENDER_QUERY_PICT_FORMATS), sizeof *reply, &len);
    if (!reply) return 0;
    size_t count = MIN(reply->num_formats, (len - sizeof *reply) / sizeof *reply->formats);
    for (size_t i = 0; i < count; i++)
        if (is_argb(&reply->formats[i])) return reply->formats[i].id;
    return 0;
}

static u32 render_create_picture(u32 drawable, u32 format) {
    enum { RENDER_CREATE_PICTURE = 4, NO_VALUES = 0 };
    u32 picture = x_new_id();
    x_call(x11.extensions.render.major, RENDER_CREATE_PICTURE, picture, drawable, format,
           NO_VALUES);
    return picture;
}

static void render_free_picture(u32 picture) {
    enum { RENDER_FREE_PICTURE = 7 };
    x_call(x11.extensions.render.major, RENDER_FREE_PICTURE, picture);
}

static u32 render_create_cursor(u32 picture, int hot_x, int hot_y) {
    enum { RENDER_CREATE_CURSOR = 27 };
    u32 cursor = x_new_id();
    x_call(x11.extensions.render.major, RENDER_CREATE_CURSOR, cursor, picture,
           x_pair(hot_x, hot_y));
    return cursor;
}

// ---- making cursors

// 0 when the server can't have it.
static u32 cursor_from_image(const CursorImage *image) {
    enum { DEPTH = 32 };
    if (!x11.extensions.render.major) return 0;
    if (!x11.cursors.argb_format) x11.cursors.argb_format = render_find_argb_format();
    size_t bytes = (size_t)image->width * (size_t)image->height * 4;
    if (!x11.cursors.argb_format || bytes + X_IMAGE_OVERHEAD > x11.connection.max_request) return 0;

    u32 pixmap = x_create_pixmap(DEPTH, x11.screen.root, image->width, image->height);
    u32 gc = x_create_gc(pixmap);
    x_put_image(&(XImagePlace){.drawable = pixmap,
                               .gc = gc,
                               .depth = DEPTH,
                               .width = image->width,
                               .height = image->height},
                image->pixels);
    u32 picture = render_create_picture(pixmap, x11.cursors.argb_format);
    u32 cursor = render_create_cursor(picture, image->hot_x, image->hot_y);
    // The cursor keeps what it needs of them.
    render_free_picture(picture);
    x_free_gc(gc);
    x_free_pixmap(pixmap);
    return cursor;
}

static u32 cursor_from_font(Cursor c) {
    // Characters of the font "cursor", from X11's cursorfont.h.
    static const u8 CHARACTERS[CURSOR_COUNT] = {
        [CURSOR_ARROW] = 68,       [CURSOR_HAND] = 60,      [CURSOR_TEXT] = 152,
        [CURSOR_RESIZE_H] = 108,   [CURSOR_RESIZE_V] = 116, [CURSOR_RESIZE_NWSE] = 14,
        [CURSOR_RESIZE_NESW] = 12, [CURSOR_MOVE] = 52,      [CURSOR_FORBIDDEN] = 0,
    };
    if (!x11.cursors.font) x11.cursors.font = x_open_font("cursor");
    return x_create_glyph_cursor(x11.cursors.font, CHARACTERS[c]);
}

static u32 make_cursor(Cursor c) {
    const DesktopSettings *s = &desktop.settings;
    Arena a = {0};
    CursorImage image;
    u32 cursor = 0;
    if (cursor_load(&a, c, s->cursor_theme, s->cursor_size, &image))
        cursor = cursor_from_image(&image);
    arena_release(&a);
    return cursor ? cursor : cursor_from_font(c);
}

void x11_cursor_show(Cursor c) {
    u32 *made = x11.cursors.made;
    if (!made[c]) made[c] = make_cursor(c);
    x_define_cursor(x11.window.id, made[c]);
}

void x11_cursors_free(void) {
    u32 *made = x11.cursors.made;
    for (int c = 0; c < CURSOR_COUNT; c++) {
        if (made[c]) x_free_cursor(made[c]);
        made[c] = 0;
    }
}
