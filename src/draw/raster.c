// The exact-area rasteriser: edges first leave their mark in a table of numbers, and one pass over
// it gives the coverage of every pixel.
#include "path.h"
#include "base/arena.h"
#include <math.h>

#define FLATNESS 0.03f // pixels a straight piece may stray from the curve

void raster_start(Raster *r, Arena *a, int width, int height) {
    *r = (Raster){.width = width, .height = height};
    r->area = NEW_ARRAY(a, float, (size_t)(width + 2) * (size_t)height);
}

static void swap(float *a, float *b) {
    float old = *a;
    *a = *b;
    *b = old;
}

// Each cell collects how much the coverage changes from the pixel on its left. An edge that crosses
// a pixel splits its height between that pixel and the next, so that a running sum over the row
// gives the exact covered area of every pixel.
static void add_row_edge(float *row, float x0, float x1, float height) {
    float left = MIN(x0, x1), right = MAX(x0, x1);
    int first = (int)left, last = (int)right;
    if (first == last) {
        float spill = (0.5f * (left + right) - (float)first) * height;
        row[first] += height - spill;
        row[first + 1] += spill;
        return;
    }
    float slope = height / (right - left); // height per pixel travelled
    float before = 0;                      // coverage given out so far
    for (int x = first; x <= last; x++) {
        float from = MAX(left, (float)x), to = MIN(right, (float)(x + 1));
        float rise = slope * (to - from);
        float inside = rise * ((float)(x + 1) - 0.5f * (from + to));
        row[x] += inside;
        row[x + 1] += rise - inside;
        before += rise;
    }
    row[last + 1] += height - before; // rounding: the row has to add up to exactly `height`
}

static float *row_of(const Raster *r, int y) {
    return r->area + (size_t)y * (size_t)(r->width + 2);
}

// An edge that is inside the mask from left to right. Rows outside the mask are skipped.
static void add_edge(Raster *r, float x0, float y0, float x1, float y1) {
    float sign = 1;
    if (y0 > y1) {
        swap(&x0, &x1);
        swap(&y0, &y1);
        sign = -1;
    }
    // Curves come in short pieces, and most stay in one row.
    if (y0 >= 0 && y1 <= (float)r->height && y1 <= (float)((int)y0 + 1)) {
        add_row_edge(row_of(r, (int)y0), x0, x1, sign * (y1 - y0));
        return;
    }
    float slope = (x1 - x0) / (y1 - y0), bottom = MIN(y1, (float)r->height);
    float y = MAX(y0, 0), x = x0 + (y - y0) * slope;
    for (int row = (int)y; y < bottom; row++) {
        float next_y = MIN((float)(row + 1), bottom);
        float next_x = next_y == y1 ? x1 : x0 + (next_y - y0) * slope;
        next_x = CLAMP(next_x, 0, (float)r->width);
        x = CLAMP(x, 0, (float)r->width);
        add_row_edge(row_of(r, row), x, next_x, sign * (next_y - y));
        x = next_x;
        y = next_y;
    }
}

// Cuts the edge where it crosses x = limit and moves the part outside onto the limit. What lies
// left of the mask still covers everything to its right, and what lies right of it covers nothing.
static void add_clipped_edge(Raster *r, float x0, float y0, float x1, float y1) {
    const float limits[2] = {0, (float)r->width};
    if (MIN(x0, x1) >= 0 && MAX(x0, x1) < limits[1]) {
        // Like a single part below: the sums round the end in the same way.
        float xb = x0 + (x1 - x0), yb = y0 + (y1 - y0);
        if (y0 != yb) add_edge(r, x0, y0, CLAMP(xb, 0, limits[1]), yb);
        return;
    }
    float cuts[4] = {0, 1, 1, 1};
    int count = 1;
    for (int i = 0; i < 2; i++) {
        if ((x0 < limits[i]) != (x1 < limits[i]))
            cuts[count++] = CLAMP((limits[i] - x0) / (x1 - x0), 0, 1);
    }
    if (count == 3 && cuts[1] > cuts[2]) swap(&cuts[1], &cuts[2]);
    cuts[count] = 1;
    for (int i = 0; i < count; i++) {
        float xa = x0 + cuts[i] * (x1 - x0), xb = x0 + cuts[i + 1] * (x1 - x0);
        float ya = y0 + cuts[i] * (y1 - y0), yb = y0 + cuts[i + 1] * (y1 - y0);
        if (ya == yb) continue;
        add_edge(r, CLAMP(xa, 0, limits[1]), ya, CLAMP(xb, 0, limits[1]), yb);
    }
}

void raster_line(Raster *r, float x, float y) {
    if (y != r->y) add_clipped_edge(r, r->x, r->y, x, y);
    r->x = x;
    r->y = y;
}

static void raster_close(Raster *r) {
    raster_line(r, r->start_x, r->start_y);
}

void raster_move(Raster *r, float x, float y) {
    raster_close(r);
    r->x = r->start_x = x;
    r->y = r->start_y = y;
}

int curve_pieces(float bend) {
    return CLAMP((int)ceilf(sqrtf(bend / FLATNESS)), 1, 64);
}

void raster_quad(Raster *r, float cx, float cy, float x, float y) {
    float x0 = r->x, y0 = r->y;
    int n = curve_pieces(0.25f * hypotf(x0 - 2 * cx + x, y0 - 2 * cy + y));
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n, u = 1 - t;
        raster_line(r, u * u * x0 + 2 * u * t * cx + t * t * x,
                    u * u * y0 + 2 * u * t * cy + t * t * y);
    }
    raster_line(r, x, y);
}

void raster_cubic(Raster *r, float c1x, float c1y, float c2x, float c2y, float x, float y) {
    float x0 = r->x, y0 = r->y;
    float bend1 = hypotf(x0 - 2 * c1x + c2x, y0 - 2 * c1y + c2y),
          bend2 = hypotf(c1x - 2 * c2x + x, c1y - 2 * c2y + y);
    int n = curve_pieces(0.75f * MAX(bend1, bend2));
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n, u = 1 - t;
        float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        raster_line(r, a * x0 + b * c1x + c * c2x + d * x, a * y0 + b * c1y + c * c2y + d * y);
    }
    raster_line(r, x, y);
}

static inline float coverage(float winding, FillRule rule) {
    float cover = fabsf(winding);
    if (rule == FILL_EVENODD) {
        if (cover >= 2) cover = fmodf(cover, 2);
        if (cover > 1) cover = 2 - cover;
    }
    return MIN(cover, 1);
}

void raster_finish(Raster *r, FillRule rule, u8 *mask) {
    raster_close(r);
    for (int y = 0; y < r->height; y++) {
        const float *row = row_of(r, y);
        float winding = 0; // how often the outline goes around this pixel
        for (int x = 0; x < r->width; x++) {
            winding += row[x];
            *mask++ = (u8)(coverage(winding, rule) * 255 + 0.5f);
        }
    }
}
