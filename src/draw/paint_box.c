// Paints boxes with borders and round corners, and their shadows.
#include "blend.h"
#include "path.h"
#include "shapes.h"
#include "base/arena.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---- round corners

static Corner make_corner(float radius) {
    int size = (int)ceilf(radius);
    u8 *loss = calloc(1, (size_t)size * (size_t)size);
    if (!loss) abort();
    const float bend = 0.5522847f; // makes a cubic curve follow a quarter circle
    Arena scratch = {0};
    Raster r;
    raster_start(&r, &scratch, size, size);
    raster_move(&r, 0, 0);
    raster_line(&r, radius, 0);
    raster_cubic(&r, radius * (1 - bend), 0, 0, radius * (1 - bend), 0, radius);
    raster_finish(&r, FILL_NONZERO, loss);
    arena_release(&scratch);
    return (Corner){radius, size, loss};
}

static Corner find_corner(CornerCache *cache, float radius) {
    if (radius <= 0) return (Corner){0};
    for (size_t i = 0; i < cache->count; i++)
        if (cache->at[i].radius == radius) return cache->at[i];
    if (cache->count == cache->room) {
        cache->room = MAX(2 * cache->room, 16);
        cache->at = realloc(cache->at, cache->room * sizeof *cache->at);
        if (!cache->at) abort();
    }
    return cache->at[cache->count++] = make_corner(radius);
}

void corner_cache_free(CornerCache *cache) {
    for (size_t i = 0; i < cache->count; i++)
        free(cache->at[i].loss);
    free(cache->at);
    *cache = (CornerCache){0};
}

// Takes from the pixels `start` to `end` what the corners take from their row. `first`: where pixel
// 0 lies in the picture.
static void cut_row(u8 *cover, int first, int start, int end, Rect box, const u8 *loss, int size) {
    int left = box.x - first, right = left + box.w - 1; // the outermost pixels of the box
    for (int i = start; i < MIN(end, left + size); i++)
        cover[i] = (u8)MAX(cover[i] - loss[i - left], 0);
    for (int i = MAX(start, right - size + 1); i < end; i++)
        cover[i] = (u8)MAX(cover[i] - loss[right - i], 0);
}

// How much of each pixel in a part of a row lies in the rounded box. Opposite corners may share a
// pixel in tiny circles, so each of the four is asked.
static void cover_row(u8 *cover, int first, int count, int y, Rect box, const Corner *corner) {
    int top = y - box.y, bottom = box.h - 1 - top, size = corner->size;
    int start = CLAMP(box.x - first, 0, count), end = CLAMP(box.x + box.w - first, start, count);
    memset(cover, 0, (size_t)count);
    if (top < 0 || bottom < 0) return;
    memset(cover + start, 255, (size_t)(end - start));
    if (top < size) cut_row(cover, first, start, end, box, corner->loss + top * size, size);
    if (bottom < size) cut_row(cover, first, start, end, box, corner->loss + bottom * size, size);
}

// ---- boxes

// `top` over `below`, neither of which is premultiplied.
static Color lay_over(Color top, Color below) {
    u32 top_alpha = top >> 24, below_alpha = scale255(below >> 24, 255 - top_alpha);
    u32 total = top_alpha + below_alpha;
    if (!total) return 0;
    Color out = total << 24;
    for (int shift = 0; shift < 24; shift += 8) {
        u32 sum = (top >> shift & 255) * top_alpha + (below >> shift & 255) * below_alpha;
        out |= (sum + total / 2) / total << shift;
    }
    return out;
}

typedef struct {
    // Around the border, and inside it.
    Rect outer, inner;
    Corner outer_corner, inner_corner;
    Color fill, border;
    int border_width;
} BoxPlan;

static inline void paint_span(u32 *row, int count, Color color) {
    if (color >> 24 == 255 && count < 4)
        for (; count > 0; count--) // most are the sides of a thin border, or nothing at all
            *row++ = color;
    else if (color >> 24 == 255)
        fill_row(row, count, color);
    else if (color_visible(color))
        tint_row(row, count, color | FULL_ALPHA, color >> 24);
}

static void scale_cover(u8 *cover, int count, Color color) {
    u32 alpha = color >> 24;
    for (int i = 0; alpha < 255 && i < count; i++)
        cover[i] = (u8)scale255(cover[i], alpha);
}

// The pixels of a row from `from` to `to`, where the rounding may show: part border, part fill and
// part what was there.
static void paint_round_part(const BoxPlan *plan, u32 *row, int y, int from, int to) {
    u8 whole[TILE], inside[TILE];
    for (int count; from < to; from += count) {
        count = MIN(to - from, TILE);
        cover_row(whole, from, count, y, plan->outer, &plan->outer_corner);
        if (!plan->border_width) {
            scale_cover(whole, count, plan->fill);
            mask_row(row + from, count, plan->fill | FULL_ALPHA, whole);
            continue;
        }
        cover_row(inside, from, count, y, plan->inner, &plan->inner_corner);
        for (int i = 0; i < count; i++) {
            inside[i] = MIN(inside[i], whole[i]);
            whole[i] = (u8)(whole[i] - inside[i]);
        }
        scale_cover(inside, count, plan->fill);
        scale_cover(whole, count, plan->border);
        mask_row_two(row + from, count, plan->fill | FULL_ALPHA, inside, plan->border | FULL_ALPHA,
                     whole);
    }
}

void paint_box(const BoxShape *box, CornerCache *corners, Picture picture, Rect area) {
    Rect at = box->at;
    int width = box->paint.border_width, end = area.x + area.w;
    BoxPlan plan = {
        .outer = at,
        .inner = rect_inset(at, width, width),
        .outer_corner = find_corner(corners, box->paint.radius),
        .inner_corner = find_corner(corners, MAX(box->paint.radius - (float)width, 0)),
        .fill = box->paint.fill,
        // The fill reaches below the border, which shows when the border is translucent.
        .border = lay_over(box->paint.border, box->paint.fill),
        .border_width = width,
    };
    for (int y = area.y; y < area.y + area.h; y++) {
        u32 *row = picture_row(picture, y);
        int from_edge = MIN(y - at.y, at.y + at.h - 1 - y);
        bool in_corner = from_edge < plan.outer_corner.size, in_border = from_edge < width;
        int side = width; // how much on each side is not the same as the middle
        if (in_corner)
            side = MAX(plan.outer_corner.size, width);
        else if (in_border)
            side = 0;
        int left = CLAMP(at.x + side, area.x, end), right = CLAMP(at.x + at.w - side, left, end);
        if (in_corner) {
            paint_round_part(&plan, row, y, area.x, left);
            paint_round_part(&plan, row, y, right, end);
        } else {
            paint_span(row + area.x, left - area.x, plan.border);
            paint_span(row + right, end - right, plan.border);
        }
        paint_span(row + left, right - left, in_border ? plan.border : plan.fill);
    }
}

// ---- shadows

// A box blurred with a Gaussian is one curve across times the same curve down. This is that curve,
// 0 to 256, at the pixel `at`, for a box from `start` to `start` + `size`.
static u32 blurred_edge(int at, int start, int size, float sigma) {
    float scale = 1 / (1.4142136f * sigma), middle = (float)at + 0.5f;
    float past_start = erff((middle - (float)start) * scale);
    float past_end = erff((middle - (float)(start + size)) * scale);
    return (u32)(0.5f * (past_start - past_end) * 256 + 0.5f);
}

// `area` is not wider than a tile.
static void paint_shadow_column(const ShadowShape *shadow, Picture picture, Rect area) {
    float sigma = MAX(0.5f * shadow->blur, 0.01f);
    u32 solid = shadow->color | FULL_ALPHA, alpha = shadow->color >> 24, across[TILE];
    u8 cover[TILE];
    for (int i = 0; i < area.w; i++)
        across[i] = alpha * blurred_edge(area.x + i, shadow->at.x, shadow->at.w, sigma);
    for (int y = area.y; y < area.y + area.h; y++) {
        u32 *row = picture_row(picture, y) + area.x;
        u32 down = blurred_edge(y, shadow->at.y, shadow->at.h, sigma);
        for (int i = 0; i < area.w; i++)
            cover[i] = (u8)((across[i] * down + (1 << 15)) >> 16);
        mask_row(row, area.w, solid, cover);
    }
}

void paint_shadow(const ShadowShape *shadow, Picture picture, Rect area) {
    int end = area.x + area.w;
    for (int x = area.x; x < end; x += TILE)
        paint_shadow_column(shadow, picture, (Rect){x, area.y, MIN(TILE, end - x), area.h});
}
