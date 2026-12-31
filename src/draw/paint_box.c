// Paints boxes with borders and round corners, and their shadows.
#include "blend.h"
#include "path.h"
#include "shapes.h"
#include "base/arena.h"
#include <math.h>
#include <stdlib.h>
#ifdef __SSE2__
#include <emmintrin.h>
#endif

// ---- plain fill

#ifdef __SSE2__
// Four pixels at a time. Return how many they did.
static int fill_opaque(u32 *p, int count, u32 solid) {
    const __m128i four = _mm_set1_epi32((int)solid);
    int i = 0;
    for (; i + 4 <= count; i += 4)
        _mm_storeu_si128((__m128i *)(p + i), four);
    return i;
}

// value / 255 in eight 16-bit numbers that have 128 for the rounding in them already.
static inline __m128i divide255(__m128i value) {
    return _mm_srli_epi16(_mm_add_epi16(value, _mm_srli_epi16(value, 8)), 8);
}

static int fill_translucent(u32 *p, int count, u32 solid, u32 alpha) {
    const __m128i zero = _mm_setzero_si128(), half = _mm_set1_epi16(128);
    const __m128i color = _mm_unpacklo_epi8(_mm_set1_epi32((int)solid), zero);
    const __m128i over = _mm_add_epi16(_mm_mullo_epi16(color, _mm_set1_epi16((i16)alpha)), half);
    const __m128i rest = _mm_set1_epi16((i16)(255 - alpha));
    int i = 0;
    for (; i + 4 <= count; i += 4) {
        __m128i under = _mm_loadu_si128((const __m128i *)(p + i));
        __m128i low = _mm_mullo_epi16(_mm_unpacklo_epi8(under, zero), rest);
        __m128i high = _mm_mullo_epi16(_mm_unpackhi_epi8(under, zero), rest);
        low = divide255(_mm_add_epi16(over, low));
        high = divide255(_mm_add_epi16(over, high));
        _mm_storeu_si128((__m128i *)(p + i), _mm_packus_epi16(low, high));
    }
    return i;
}
#else
static int fill_opaque(u32 *p, int count, u32 solid) {
    (void)p, (void)count, (void)solid;
    return 0;
}
static int fill_translucent(u32 *p, int count, u32 solid, u32 alpha) {
    (void)p, (void)count, (void)solid, (void)alpha;
    return 0;
}
#endif

static void fill_span(u32 *p, int count, Color color) {
    u32 alpha = color >> 24, solid = color | OPAQUE;
    if (!alpha) return;
    if (alpha == 255) {
        for (int i = fill_opaque(p, count, solid); i < count; i++)
            p[i] = solid;
    } else {
        for (int i = fill_translucent(p, count, solid, alpha); i < count; i++)
            p[i] = mix(solid, p[i], alpha);
    }
}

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

// The covered part of a pixel of a rounded box. Opposite corners may share a pixel in tiny circles,
// hence the sum.
static u32 rounded_coverage(const Corner *corner, Rect box, int x, int y) {
    if (!rect_contains(box, x, y)) return 0;
    int left = x - box.x, top = y - box.y;
    int right = box.w - 1 - left, bottom = box.h - 1 - top;
    int size = corner->size, loss = 0;
    if (top < size && left < size) loss += corner->loss[top * size + left];
    if (top < size && right < size) loss += corner->loss[top * size + right];
    if (bottom < size && left < size) loss += corner->loss[bottom * size + left];
    if (bottom < size && right < size) loss += corner->loss[bottom * size + right];
    return (u32)MAX(255 - loss, 0);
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
    Rect outer, inner; // around the border, and inside it
    Corner outer_corner, inner_corner;
    Color fill, border;
    int border_width;
} BoxPlan;

// A pixel that is part border, part fill and part what was there.
static u32 mix_edge(const BoxPlan *plan, u32 under, u32 fill, u32 border) {
    u32 total = MIN(fill + border, 255), out = 0;
    Color fill_color = plan->fill | OPAQUE, border_color = plan->border | OPAQUE;
    for (int shift = 0; shift < 32; shift += 8) {
        u32 sum = (fill_color >> shift & 255) * fill + (border_color >> shift & 255) * border
                  + (under >> shift & 255) * (255 - total) + 127;
        out |= MIN(sum / 255, 255) << shift;
    }
    return out;
}

// The pixels of a row from `from` to `to`, where the rounding may show.
static void paint_round_part(const BoxPlan *plan, u32 *row, int y, int from, int to) {
    for (int x = from; x < to; x++) {
        u32 whole = rounded_coverage(&plan->outer_corner, plan->outer, x, y), inside = whole;
        if (plan->border_width)
            inside = MIN(rounded_coverage(&plan->inner_corner, plan->inner, x, y), whole);
        u32 fill = scale255(plan->fill >> 24, inside);
        u32 border = scale255(plan->border >> 24, whole - inside);
        if (fill + border) row[x] = mix_edge(plan, row[x], fill, border);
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
            fill_span(row + area.x, left - area.x, plan.border);
            fill_span(row + right, end - right, plan.border);
        }
        fill_span(row + left, right - left, in_border ? plan.border : plan.fill);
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
    u32 solid = shadow->color | OPAQUE, alpha = shadow->color >> 24, across[TILE];
    for (int i = 0; i < area.w; i++)
        across[i] = alpha * blurred_edge(area.x + i, shadow->at.x, shadow->at.w, sigma);
    for (int y = area.y; y < area.y + area.h; y++) {
        u32 *row = picture_row(picture, y) + area.x;
        u32 down = blurred_edge(y, shadow->at.y, shadow->at.h, sigma);
        for (int i = 0; i < area.w; i++) {
            u32 cover = (across[i] * down + (1 << 15)) >> 16;
            if (cover) row[i] = mix(solid, row[i], cover);
        }
    }
}

void paint_shadow(const ShadowShape *shadow, Picture picture, Rect area) {
    int end = area.x + area.w;
    for (int x = area.x; x < end; x += TILE)
        paint_shadow_column(shadow, picture, (Rect){x, area.y, MIN(TILE, end - x), area.h});
}
