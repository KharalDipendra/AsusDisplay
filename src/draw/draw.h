// Software renderer. A frame is first recorded as a list of shapes; draw_end() then compares it with the last frame tile by tile and
// paints only the tiles that changed. Colours are 0xAARRGGBB (see theme.h), the picture is premultiplied.
#pragma once
#include "icons.h"
#include "text.h"
#include "ui/theme.h"
#include "desktop/window.h"

typedef struct Canvas Canvas;

typedef struct {
    Color fill, border;                                     // alpha 0: none
    int border_width;
    float radius;                                           // of the outer edge; limited to half the box
} BoxPaint;

Canvas *canvas_new(void);
void canvas_free(Canvas *c);

void draw_begin(Canvas *c, int width, int height);          // pixels, like all sizes here
void draw_clip(Canvas *c, Rect r);                          // everything until draw_unclip() stays inside r and the clips around it
void draw_unclip(Canvas *c);
void draw_box(Canvas *c, Rect r, BoxPaint paint);
void draw_shadow(Canvas *c, Rect r, float blur, Color color);  // of a box at r. CSS blur radius
void draw_icon(Canvas *c, Icon icon, int x, int y, int size, Color color);
void draw_text(Canvas *c, const TextLine *t, int start, int end, float x, int baseline, Color color);  // glyphs [start, end); x: of `start`

// Paints into `pixels` (stride in pixels), which must still hold the last frame unless `everything` is set. Returns the changed areas.
const Rect *draw_end(Canvas *c, u32 *pixels, int stride, bool everything, size_t *count);

Rect rect_intersect(Rect a, Rect b);                        // w and h are 0 when they do not touch
bool rect_contains(Rect r, int x, int y);
