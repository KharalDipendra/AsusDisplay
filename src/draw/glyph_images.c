// Draws glyphs from their outlines and keeps the pictures.
#include "path.h"
#include "text_engine.h"
#include "base/arena.h"
#include <math.h>
#include <string.h>

#define MAX_GLYPH_PIXELS 512 // in either direction

// ---- lining up with the pixels

// Moves the baseline, the top of the small letters and the top of the capitals onto whole pixels
// and stretches what lies between, which makes small text sharp. This is known as light hinting.
typedef struct {
    // Heights above the baseline in pixels, from the bottom up.
    float from[3], to[3];
    int count;
} HeightMap;

static void add_height(HeightMap *map, float from, float to) {
    map->from[map->count] = from;
    map->to[map->count] = to;
    map->count++;
}

// Small letters are easier to read when their height is rounded up rather than down. This is the
// usual rule for CFF fonts below 40 pixels. TrueType fonts are drawn for plain rounding.
static float whole_height(const Font *font, int units, float scale) {
    float boost = 0;
    if (font->cff.table.length)
        boost = CLAMP(0.6f - 0.015f * scale * (float)font->units_per_em, 0, 0.49f);
    return MAX(roundf((float)units * scale + boost), 1);
}

// Round letters reach a little past the lines that the others stand on, which small sizes cannot
// show, so their edge counts as the line.
static HeightMap line_up_heights(const Font *font, OutlineBox box, float scale) {
    HeightMap map = {0};
    float overshoot = 0.025f * (float)font->units_per_em;
    float x_height = (float)font->x_height, cap_height = (float)font->cap_height;
    bool round_bottom = box.bottom < 0 && box.bottom > -overshoot;
    bool small = box.top >= x_height - 1 && box.top < x_height + overshoot;
    bool capital = box.top >= cap_height - 1 && box.top < cap_height + overshoot;
    add_height(&map, round_bottom ? box.bottom * scale : 0, 0);
    if (small || !capital)
        add_height(&map, (small ? box.top : x_height) * scale,
                   whole_height(font, font->x_height, scale));
    if (capital) add_height(&map, box.top * scale, whole_height(font, font->cap_height, scale));
    return map;
}

static float map_height(const HeightMap *map, float y) {
    const float *from = map->from, *to = map->to;
    if (y <= from[0]) return y - from[0] + to[0];
    for (int i = 1; i < map->count; i++) {
        if (y > from[i]) continue;
        return to[i - 1] + (y - from[i - 1]) * (to[i] - to[i - 1]) / (from[i] - from[i - 1]);
    }
    int last = map->count - 1;
    return y - from[last] + to[last];
}

// ---- drawing

// Turns three samples per pixel into red, green and blue, each softened with its neighbours so that
// the colours stay faint.
static void filter_subpixels(const u8 *samples, int width, int height, u8 *out) {
    static const int WEIGHTS[5] = {8, 77, 86, 77, 8}; // of 256
    int row = 3 * width;
    for (int y = 0; y < height; y++, samples += row) {
        for (int x = 0; x < row; x++) {
            int sum = 0;
            for (int i = 0; i < 5; i++) {
                int from = x + i - 2;
                if (from >= 0 && from < row) sum += WEIGHTS[i] * samples[from];
            }
            *out++ = (u8)(sum >> 8);
        }
    }
}

// From font units to a place on the mask.
typedef struct {
    float scale;
    // To the right, less than a pixel.
    float shift;
    // Of the mask, from the pen.
    float left, top;
    // For each pixel of the width: 1, or 3 with subpixel smoothing.
    int samples;
    HeightMap heights;
} Placement;

static float place_x(const Placement *to, float x) {
    return (x * to->scale + to->shift - to->left) * (float)to->samples;
}

static float place_y(const Placement *to, float y) {
    return to->top - map_height(&to->heights, y * to->scale);
}

static void trace_outline(Raster *r, const Outline *outline, const Placement *to) {
    for (int i = 0; i < outline->count; i++) {
        const Segment *segment = &outline->at[i];
        float x[3], y[3];
        for (int p = 0; p < segment_points(segment->kind); p++) {
            x[p] = place_x(to, segment->x[p]);
            y[p] = place_y(to, segment->y[p]);
        }
        switch (segment->kind) {
        case SEGMENT_MOVE: raster_move(r, x[0], y[0]); break;
        case SEGMENT_LINE: raster_line(r, x[0], y[0]); break;
        case SEGMENT_QUAD: raster_quad(r, x[0], y[0], x[1], y[1]); break;
        case SEGMENT_CUBIC: raster_cubic(r, x[0], y[0], x[1], y[1], x[2], y[2]); break;
        }
    }
}

// Finds the size of the picture. Returns false when there is none, or a damaged font asks for one
// that is absurdly large or far away.
static bool place_glyph(const Font *font, OutlineBox box, Placement *to, GlyphImage *image) {
    int margin = to->samples > 1 ? 1 : 0; // the filter spreads into the next pixel
    to->heights = line_up_heights(font, box, to->scale);
    to->left = floorf(box.left * to->scale + to->shift) - (float)margin;
    to->top = ceilf(map_height(&to->heights, box.top * to->scale));
    float right = ceilf(box.right * to->scale + to->shift) + (float)margin;
    float bottom = floorf(map_height(&to->heights, box.bottom * to->scale));
    float width = right - to->left, height = to->top - bottom;
    const float furthest = 4 * MAX_GLYPH_PIXELS;
    if (!(width > 0 && height > 0 && width <= MAX_GLYPH_PIXELS && height <= MAX_GLYPH_PIXELS))
        return false; // also when one of them is not a number
    if (fabsf(to->left) > furthest || fabsf(to->top) > furthest) return false;
    image->left = (i16)to->left;
    image->top = (i16)-to->top;
    image->width = (i16)width;
    image->height = (i16)height;
    return true;
}

static GlyphImage draw_glyph(TextEngine *engine, const Glyph *glyph, float pixel_size,
                             int quarter) {
    const Font *font = &engine->fonts.faces[glyph->face].font;
    GlyphCache *cache = &engine->glyphs;
    GlyphImage image = {0};
    Outline outline;
    if (!font_outline(font, glyph->index, &cache->scratch, &outline)) return image;
    Placement to = {.scale = pixel_size / (float)font->units_per_em,
                    .shift = 0.25f * (float)quarter,
                    .samples = engine->subpixel ? 3 : 1};
    if (!place_glyph(font, outline_box(&outline), &to, &image)) return image;

    Raster r;
    raster_start(&r, &cache->scratch, image.width * to.samples, image.height);
    trace_outline(&r, &outline, &to);
    size_t bytes = (size_t)image.width * (size_t)image.height * (size_t)to.samples;
    u8 *mask = arena_alloc(&cache->arena, bytes);
    if (engine->subpixel) {
        u8 *samples = arena_alloc(&cache->scratch, bytes);
        raster_finish(&r, FILL_NONZERO, samples);
        filter_subpixels(samples, image.width, image.height, mask);
    } else {
        raster_finish(&r, FILL_NONZERO, mask);
    }
    cache->bytes += bytes;
    image.mask = mask;
    return image;
}

// ---- keeping

#define GLYPH_SLOTS (1 << GLYPH_SLOT_BITS)
#define MOST_GLYPHS (GLYPH_SLOTS * 3 / 4) // searching slows down when nearly all slots are taken
#define MOST_GLYPH_BYTES (4 << 20)

static u64 glyph_key(const Glyph *glyph, float pixel_size, int quarter) {
    u32 size_bits;
    memcpy(&size_bits, &pixel_size, sizeof size_bits);
    return 1ull << 63 | (u64)size_bits << 27 | (u64)glyph->face << 19 | (u64)quarter << 17
           | (u64)glyph->index;
}

// Where the glyph with this key is, or belongs.
static GlyphSlot *find_slot(GlyphCache *cache, u64 key) {
    size_t i = (key * 0x9e3779b97f4a7c15ull) >> (64 - GLYPH_SLOT_BITS);
    while (cache->slots[i].key && cache->slots[i].key != key)
        i = (i + 1) % GLYPH_SLOTS;
    return &cache->slots[i];
}

const GlyphImage *glyph_image(TextEngine *engine, const Glyph *glyph, float pixel_size,
                              int quarter) {
    GlyphCache *cache = &engine->glyphs;
    u64 key = glyph_key(glyph, pixel_size, quarter);
    GlyphSlot *slot = find_slot(cache, key);
    if (slot->key) return &slot->image;
    if (cache->count >= MOST_GLYPHS || cache->bytes > MOST_GLYPH_BYTES) {
        glyph_cache_clear(cache);
        slot = find_slot(cache, key);
    }
    slot->key = key;
    slot->image = draw_glyph(engine, glyph, pixel_size, quarter);
    cache->count++;
    arena_reset(&cache->scratch);
    return &slot->image;
}

void glyph_cache_clear(GlyphCache *cache) {
    memset(cache->slots, 0, sizeof cache->slots);
    arena_reset(&cache->arena);
    cache->count = cache->bytes = 0;
}

void glyph_cache_release(GlyphCache *cache) {
    arena_release(&cache->arena);
    arena_release(&cache->scratch);
}
