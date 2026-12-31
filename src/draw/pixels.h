// What pictures are described with: places and colours.
#pragma once
#include "base/types.h"

// In pixels, from the top left corner of the picture.
typedef struct {
    int x, y, w, h;
} Rect;
typedef struct {
    const Rect *at;
    size_t count;
} RectList;

// w and h are 0 when they do not touch.
Rect rect_intersect(Rect a, Rect b);
Rect rect_inset(Rect r, int dx, int dy);
bool rect_contains(Rect r, int x, int y);
bool rect_covers(Rect outer, Rect inner);

// 0xAARRGGBB, not premultiplied.
typedef u32 Color;

Color color_fade(Color c, float opacity);
static inline bool color_visible(Color c) {
    return c >> 24 != 0;
}
