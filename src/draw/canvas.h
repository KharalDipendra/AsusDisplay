// The software renderer. A frame is first written down as a list of shapes. canvas_finish() then
// compares it with the frame before, tile by tile, and paints only what is different.
//
//     canvas_begin(canvas, width, height);
//     draw_box(canvas, (Rect){10, 10, 100, 40}, (BoxPaint){.fill = 0xff202020, .radius = 6});
//     draw_text(canvas, line, 0, line->count, 20, 35, 0xffffffff);
//     RectList changed = canvas_finish(canvas, (Picture){pixels, stride}, false);
//
// All sizes are in pixels. Shapes lie on top of the ones before them.
#pragma once
#include "icons.h"
#include "pixels.h"
#include "text.h"
#include "base/types.h"

typedef struct Canvas Canvas;

// Takes the pictures of glyphs from `text`, which has to live longer.
Canvas *canvas_new(TextEngine *text);
void canvas_free(Canvas *c);

void canvas_begin(Canvas *c, int width, int height);

// Until canvas_unclip(), nothing is drawn outside `r` and the clips around it.
void canvas_clip(Canvas *c, Rect r);
void canvas_unclip(Canvas *c);

typedef struct {
    // Alpha 0: none.
    Color fill, border;
    // Inside the box.
    int border_width;
    // Of the outer edge; at most half the box counts.
    float radius;
} BoxPaint;
void draw_box(Canvas *c, Rect r, BoxPaint paint);

// The shadow of a box at `r`. `blur` is what CSS calls the blur radius.
void draw_shadow(Canvas *c, Rect r, float blur, Color color);

void draw_icon(Canvas *c, Icon icon, int x, int y, int size, Color color);

// The glyphs from `start` up to, but not including, `end`. `x` is where the first one stands. The
// line has to stay valid until canvas_finish().
void draw_text(Canvas *c, const TextLine *line, int start, int end, float x, int baseline,
               Color color);

typedef struct {
    // 0xAARRGGBB, premultiplied.
    u32 *pixels;
    // Pixels from one row to the next.
    int stride;
} Picture;
// Paints what has changed. The picture must hold the last frame still, unless `everything` is set.
// The areas are valid until the next call.
RectList canvas_finish(Canvas *c, Picture picture, bool everything);
