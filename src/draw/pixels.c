#include "pixels.h"

Rect rect_intersect(Rect a, Rect b) {
    int left = MAX(a.x, b.x), right = MIN(a.x + a.w, b.x + b.w);
    int top = MAX(a.y, b.y), bottom = MIN(a.y + a.h, b.y + b.h);
    return (Rect){left, top, MAX(right - left, 0), MAX(bottom - top, 0)};
}

Rect rect_inset(Rect r, int dx, int dy) {
    return (Rect){r.x + dx, r.y + dy, MAX(r.w - 2 * dx, 0), MAX(r.h - 2 * dy, 0)};
}

bool rect_contains(Rect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

bool rect_covers(Rect outer, Rect inner) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w
           && inner.y + inner.h <= outer.y + outer.h;
}

Color color_fade(Color c, float opacity) {
    u32 alpha = (u32)((float)(c >> 24) * opacity + 0.5f);
    return alpha << 24 | (c & 0xffffff);
}
