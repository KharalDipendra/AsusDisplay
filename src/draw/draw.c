#include "draw.h"
#include "path.h"
#include "base/arena.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef __SSE2__
#include <emmintrin.h>
#endif

#define TILE 64
#define MAX_CLIPS 32

typedef enum { SHAPE_BOX, SHAPE_SHADOW, SHAPE_ICON, SHAPE_TEXT } ShapeKind;

typedef struct {
    ShapeKind kind;
    Rect area; // the pixels it may touch: its bounds inside the clips
    Rect at;   // the box, or the icon's place; text: y is the baseline
    Color color, border;
    int border_width, start, end; // text: glyphs from start to end
    float radius, x;              // radius of the corners or of the blur; left edge of the text
    Icon icon;
    const TextLine *text;
} Shape;

struct Canvas {
    int width, height;
    Shape *shapes;
    size_t shape_count, shape_room;
    Rect clips[MAX_CLIPS];
    int clip_count;
    u64 *tiles, *last_tiles; // what each tile shows, as a hash over the shapes that touch it
    int columns, rows;
    Rect *changed;
    bool resized;
};

Rect rect_intersect(Rect a, Rect b) {
    int x0 = MAX(a.x, b.x), y0 = MAX(a.y, b.y), x1 = MIN(a.x + a.w, b.x + b.w),
        y1 = MIN(a.y + a.h, b.y + b.h);
    return (Rect){x0, y0, MAX(x1 - x0, 0), MAX(y1 - y0, 0)};
}
bool rect_contains(Rect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}
static bool rect_covers(Rect outer, Rect inner) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w
           && inner.y + inner.h <= outer.y + outer.h;
}
static Rect rect_inset(Rect r, int dx, int dy) {
    return (Rect){r.x + dx, r.y + dy, MAX(r.w - 2 * dx, 0), MAX(r.h - 2 * dy, 0)};
}

static void *grown(void *old, size_t bytes) {
    void *p = realloc(old, bytes);
    if (!p) abort();
    return p;
}

// ---- recording

Canvas *canvas_new(void) {
    Canvas *c = calloc(1, sizeof *c);
    if (!c) abort();
    return c;
}
void canvas_free(Canvas *c) {
    if (!c) return;
    free(c->shapes);
    free(c->tiles);
    free(c->last_tiles);
    free(c->changed);
    free(c);
}

void draw_begin(Canvas *c, int width, int height) {
    c->shape_count = 0;
    c->clip_count = 1;
    c->clips[0] = (Rect){0, 0, width, height};
    if (c->width == width && c->height == height) return;
    c->width = width;
    c->height = height;
    c->columns = (width + TILE - 1) / TILE;
    c->rows = (height + TILE - 1) / TILE;
    c->resized = true;
    size_t count = (size_t)MAX(c->columns * c->rows, 1);
    c->tiles = grown(c->tiles, count * sizeof(u64));
    c->last_tiles = grown(c->last_tiles, count * sizeof(u64));
    c->changed = grown(c->changed, count * sizeof(Rect));
}

void draw_clip(Canvas *c, Rect r) {
    if (c->clip_count == MAX_CLIPS) abort();
    c->clips[c->clip_count] = rect_intersect(c->clips[c->clip_count - 1], r);
    c->clip_count++;
}
void draw_unclip(Canvas *c) {
    c->clip_count--;
}

static void record(Canvas *c, Shape shape, Rect bounds) {
    shape.area = rect_intersect(bounds, c->clips[c->clip_count - 1]);
    if (!shape.area.w || !shape.area.h) return;
    if (c->shape_count == c->shape_room) {
        c->shape_room = MAX(2 * c->shape_room, 256);
        c->shapes = grown(c->shapes, c->shape_room * sizeof(Shape));
    }
    c->shapes[c->shape_count++] = shape;
}

static bool visible(Color color) {
    return color >> 24 != 0;
}

void draw_box(Canvas *c, Rect r, BoxPaint paint) {
    if (!visible(paint.border)) paint.border_width = 0;
    if (!visible(paint.fill) && !paint.border_width) return;
    float most = 0.5f * (float)MIN(r.w, r.h);
    record(c,
           (Shape){.kind = SHAPE_BOX,
                   .at = r,
                   .color = paint.fill,
                   .border = paint.border,
                   .border_width = paint.border_width,
                   .radius = MIN(paint.radius, most)},
           r);
}
void draw_shadow(Canvas *c, Rect r, float blur, Color color) {
    int reach = (int)ceilf(1.5f * blur); // three standard deviations
    if (visible(color))
        record(c, (Shape){.kind = SHAPE_SHADOW, .at = r, .color = color, .radius = blur},
               rect_inset(r, -reach, -reach));
}
void draw_icon(Canvas *c, Icon icon, int x, int y, int size, Color color) {
    Rect at = {x, y, size, size};
    if (visible(color) && icon != ICON_NONE)
        record(c, (Shape){.kind = SHAPE_ICON, .at = at, .color = color, .icon = icon}, at);
}
void draw_text(Canvas *c, const TextLine *t, int start, int end, float x, int baseline,
               Color color) {
    if (start >= end || !visible(color)) return;
    float width = (end < t->count ? t->glyphs[end].x : t->width) - t->glyphs[start].x;
    int spare = (int)ceilf(0.5f * t->size) + 1,
        above = (int)ceilf(1.25f * t->size) + 1; // letters lean out of their own width
    Rect bounds = {(int)floorf(x) - spare, baseline - above, (int)ceilf(width) + 2 * spare,
                   above + spare};
    record(c,
           (Shape){.kind = SHAPE_TEXT,
                   .at = {0, baseline, 0, 0},
                   .color = color,
                   .start = start,
                   .end = end,
                   .x = x,
                   .text = t},
           bounds);
}

// ---- blending

// Two 8-bit channels in each 32-bit word, 16 bits apart: (channel * alpha + under * (255 - alpha))
// / 255, rounded.
static u32 mix_pair(u32 over, u32 under, u32 alpha) {
    u32 sum = over * alpha + under * (255 - alpha) + 0x00800080;
    return (sum + (sum >> 8 & 0x00ff00ff)) >> 8 & 0x00ff00ff;
}
// `color` has to be opaque; `alpha` says how much of it to show.
static u32 mix(u32 color, u32 under, u32 alpha) {
    u32 even = mix_pair(color & 0x00ff00ff, under & 0x00ff00ff, alpha);
    u32 odd = mix_pair(color >> 8 & 0x00ff00ff, under >> 8 & 0x00ff00ff, alpha);
    return even | odd << 8;
}
static u32 scale255(u32 a, u32 b) { // a * b / 255, rounded
    u32 product = a * b + 128;
    return (product + (product >> 8)) >> 8;
}

static void fill_span(u32 *p, int count, Color color) {
    u32 alpha = color >> 24, solid = color | 0xff000000;
    int i = 0;
    if (!alpha) return;
#ifdef __SSE2__
    const __m128i wide = _mm_set1_epi32((int)solid);
    if (alpha == 255) {
        for (; i + 4 <= count; i += 4)
            _mm_storeu_si128((__m128i *)(p + i), wide);
    } else {
        const __m128i zero = _mm_setzero_si128(), half = _mm_set1_epi16(128),
                      rest = _mm_set1_epi16((i16)(255 - alpha));
        const __m128i over = _mm_add_epi16(
            _mm_mullo_epi16(_mm_unpacklo_epi8(wide, zero), _mm_set1_epi16((i16)alpha)), half);
        for (; i + 4 <= count; i += 4) {
            __m128i under = _mm_loadu_si128((const __m128i *)(p + i));
            __m128i low = _mm_add_epi16(over,
                                        _mm_mullo_epi16(_mm_unpacklo_epi8(under, zero), rest));
            __m128i high = _mm_add_epi16(over,
                                         _mm_mullo_epi16(_mm_unpackhi_epi8(under, zero), rest));
            low = _mm_srli_epi16(_mm_add_epi16(low, _mm_srli_epi16(low, 8)), 8);
            high = _mm_srli_epi16(_mm_add_epi16(high, _mm_srli_epi16(high, 8)), 8);
            _mm_storeu_si128((__m128i *)(p + i), _mm_packus_epi16(low, high));
        }
    }
#endif
    for (; i < count; i++)
        p[i] = alpha == 255 ? solid : mix(solid, p[i], alpha);
}

// ---- boxes

// How much a rounded corner takes away from each pixel of its square, 0 to 255, for the top left
// corner.
typedef struct {
    float radius;
    int size;
    u8 *loss;
} Corner;

static Corner corner(float radius) {
    static Corner *known; // a dozen for each window scale, so they are kept for good
    static size_t count, room;
    if (radius <= 0) return (Corner){0};
    for (size_t i = 0; i < count; i++)
        if (known[i].radius == radius) return known[i];
    int size = (int)ceilf(radius);
    const float bend = 0.5522847f; // makes a cubic curve follow a quarter circle
    size_t cells = (size_t)size * (size_t)size;
    u8 *loss = calloc(1, cells);
    if (!loss) abort();
    Arena scratch = {0};
    Raster r;
    raster_start(&r, &scratch, size, size);
    raster_move(&r, 0, 0);
    raster_line(&r, radius, 0);
    raster_cubic(&r, radius * (1 - bend), 0, 0, radius * (1 - bend), 0, radius);
    raster_finish(&r, FILL_NONZERO, loss);
    arena_release(&scratch);
    if (count == room) known = grown(known, (room = room ? 2 * room : 16) * sizeof *known);
    return known[count++] = (Corner){radius, size, loss};
}

// The covered part of a pixel of a rounded box. Opposite corners may share a pixel in tiny circles,
// hence the sum.
static u32 rounded_coverage(const Corner *corner, Rect box, int x, int y) {
    if (!rect_contains(box, x, y)) return 0;
    int left = x - box.x, top = y - box.y, right = box.w - 1 - left, bottom = box.h - 1 - top,
        size = corner->size, loss = 0;
    if (top < size && left < size) loss += corner->loss[top * size + left];
    if (top < size && right < size) loss += corner->loss[top * size + right];
    if (bottom < size && left < size) loss += corner->loss[bottom * size + left];
    if (bottom < size && right < size) loss += corner->loss[bottom * size + right];
    return (u32)MAX(255 - loss, 0);
}

// A translucent border lies on top of the fill, which reaches below it.
static Color over(Color top, Color below) {
    u32 a = top >> 24, b = scale255(below >> 24, 255 - a), total = a + b;
    if (!total) return 0;
    Color out = total << 24;
    for (int shift = 0; shift < 24; shift += 8) {
        u32 mixed = ((top >> shift & 255) * a + (below >> shift & 255) * b + total / 2) / total;
        out |= mixed << shift;
    }
    return out;
}

typedef struct {
    const Shape *shape;
    Rect inner;
    Corner outer_corner, inner_corner;
    Color border;
} BoxPlan;

// Pixels where the rounding shows: part border, part fill, part what was there.
static void box_corner_pixels(const BoxPlan *b, u32 *row, int y, int from, int to) {
    const Shape *s = b->shape;
    for (int x = from; x < to; x++) {
        u32 whole = rounded_coverage(&b->outer_corner, s->at, x, y);
        u32 inside = s->border_width ? rounded_coverage(&b->inner_corner, b->inner, x, y) : whole;
        inside = MIN(inside, whole);
        u32 fill = scale255(s->color >> 24, inside),
            border = scale255(b->border >> 24, whole - inside), total = fill + border;
        if (!total) continue;
        if (total > 255) total = 255;
        u32 out = 0;
        for (int shift = 0; shift < 32; shift += 8) {
            u32 a = shift == 24 ? 255 : s->color >> shift & 255,
                c = shift == 24 ? 255 : b->border >> shift & 255;
            u32 sum = a * fill + c * border + (row[x] >> shift & 255) * (255 - total) + 127;
            out |= MIN(sum / 255, 255) << shift;
        }
        row[x] = out;
    }
}

static void paint_box(const Shape *s, u32 *pixels, int stride, Rect area) {
    BoxPlan b = {.shape = s,
                 .inner = rect_inset(s->at, s->border_width, s->border_width),
                 .border = over(s->border, s->color)};
    b.outer_corner = corner(s->radius);
    b.inner_corner = corner(MAX(s->radius - (float)s->border_width, 0));
    int corner_width = MAX(b.outer_corner.size, s->border_width), end = area.x + area.w;
    for (int y = area.y; y < area.y + area.h; y++) {
        u32 *row = pixels + (size_t)y * (size_t)stride;
        int from_edge = MIN(y - s->at.y, s->at.y + s->at.h - 1 - y);
        bool in_corner = from_edge < b.outer_corner.size, in_border = from_edge < s->border_width;
        int side = in_corner   ? corner_width
                   : in_border ? 0
                               : s->border_width; // how much on each side is not plain fill
        int left = CLAMP(s->at.x + side, area.x, end),
            right = CLAMP(s->at.x + s->at.w - side, left, end);
        if (in_corner) {
            box_corner_pixels(&b, row, y, area.x, left);
            box_corner_pixels(&b, row, y, right, end);
        } else {
            fill_span(row + area.x, left - area.x, b.border);
            fill_span(row + right, end - right, b.border);
        }
        fill_span(row + left, right - left, in_border ? b.border : s->color);
    }
}

// ---- shadows

// A box blurred with a Gaussian is one curve across times the same curve down. This is that curve,
// 0 to 256, at pixel `at`.
static u32 blurred_edge(int at, int start, int size, float sigma) {
    float scale = 1 / (1.4142136f * sigma), middle = (float)at + 0.5f;
    float cover = 0.5f
                  * (erff((middle - (float)start) * scale)
                     - erff((middle - (float)(start + size)) * scale));
    return (u32)(cover * 256 + 0.5f);
}
static void paint_shadow(const Shape *s, u32 *pixels, int stride, Rect area) {
    float sigma = MAX(0.5f * s->radius, 0.01f);
    u32 across[TILE], solid = s->color | 0xff000000, alpha = s->color >> 24;
    for (int x0 = area.x; x0 < area.x + area.w; x0 += TILE) {
        int count = MIN(TILE, area.x + area.w - x0);
        for (int i = 0; i < count; i++)
            across[i] = alpha * blurred_edge(x0 + i, s->at.x, s->at.w, sigma);
        for (int y = area.y; y < area.y + area.h; y++) {
            u32 *row = pixels + (size_t)y * (size_t)stride + x0,
                down = blurred_edge(y, s->at.y, s->at.h, sigma);
            for (int i = 0; i < count; i++) {
                u32 a = (across[i] * down + (1 << 15)) >> 16;
                if (a) row[i] = mix(solid, row[i], a);
            }
        }
    }
}

// ---- text and icons

// Blending as screens store colours makes light text on dark look thicker and dark text on light
// thinner than it is. This table corrects the coverage for the brightness of the text, with the
// constants that DirectWrite uses for a gamma of 1.8.
typedef struct {
    Color color;
    bool subpixel, filled;
    u8 at[3][256];
} Correction;

static void fill_correction(u8 table[256], float brightness, float contrast) {
    const float a = 0.148054f, b = -0.894594f, c = 1.475907f, d = -0.324668f;
    for (int i = 0; i < 256; i++) {
        float cover = (float)i / 255;
        cover = cover * (contrast + 1) / (cover * contrast + 1);
        cover += cover * (1 - cover) * ((brightness * a + b) * cover + brightness * c + d);
        table[i] = (u8)(CLAMP(cover, 0, 1) * 255 + 0.5f);
    }
}
static const Correction *correction(Color color, bool subpixel) {
    static Correction cache[16];
    static size_t next;
    color &= 0xffffff;
    for (size_t i = 0; i < COUNT(cache); i++) {
        if (cache[i].filled && cache[i].color == color && cache[i].subpixel == subpixel)
            return &cache[i];
    }
    Correction *made = &cache[next++ % COUNT(cache)];
    float red = (float)(color >> 16) / 255, green = (float)(color >> 8 & 255) / 255,
          blue = (float)(color & 255) / 255;
    float brightness = 0.3f * red + 0.59f * green + 0.11f * blue;
    float contrast = (subpixel ? 0.5f : 1.0f) * CLAMP(4 * (0.75f - brightness), 0, 1);
    *made = (Correction){.color = color, .subpixel = subpixel, .filled = true};
    fill_correction(made->at[0], subpixel ? red : brightness, contrast);
    if (subpixel) {
        fill_correction(made->at[1], green, contrast);
        fill_correction(made->at[2], blue, contrast);
    }
    return made;
}

static void paint_mask(const u8 *mask, Rect at, Color color, u32 *pixels, int stride, Rect area) {
    area = rect_intersect(at, area);
    const u8 *table = correction(color, false)->at[0];
    u32 solid = color | 0xff000000, alpha = color >> 24;
    for (int y = area.y; y < area.y + area.h; y++) {
        const u8 *cover = mask + (size_t)(y - at.y) * (size_t)at.w + (area.x - at.x);
        u32 *row = pixels + (size_t)y * (size_t)stride + area.x;
        for (int x = 0; x < area.w; x++) {
            if (cover[x]) row[x] = mix(solid, row[x], scale255(table[cover[x]], alpha));
        }
    }
}
static u32 mix_channel(u32 color, u32 under, int shift, u32 alpha) {
    return (scale255(color >> shift & 255, alpha) + scale255(under >> shift & 255, 255 - alpha))
           << shift;
}
static void paint_subpixel_mask(const u8 *mask, Rect at, Color color, u32 *pixels, int stride,
                                Rect area) {
    area = rect_intersect(at, area);
    const Correction *table = correction(color, true);
    u32 alpha = color >> 24;
    for (int y = area.y; y < area.y + area.h; y++) {
        const u8 *cover = mask + ((size_t)(y - at.y) * (size_t)at.w + (size_t)(area.x - at.x)) * 3;
        u32 *row = pixels + (size_t)y * (size_t)stride + area.x;
        for (int x = 0; x < area.w; x++, cover += 3) {
            if (!(cover[0] | cover[1] | cover[2])) continue;
            row[x] = 0xff000000
                     | mix_channel(color, row[x], 16, scale255(table->at[0][cover[0]], alpha))
                     | mix_channel(color, row[x], 8, scale255(table->at[1][cover[1]], alpha))
                     | mix_channel(color, row[x], 0, scale255(table->at[2][cover[2]], alpha));
        }
    }
}

static void paint_text(const Shape *s, u32 *pixels, int stride, Rect area) {
    const TextLine *t = s->text;
    float origin = s->x - t->glyphs[s->start].x, reach = 0.5f * t->size + 1;
    for (int i = s->start; i < s->end; i++) {
        const Glyph *g = &t->glyphs[i];
        float x = origin + g->x;
        if (g->space || x > (float)(area.x + area.w) + reach) continue;
        if ((i + 1 < t->count ? origin + t->glyphs[i + 1].x : origin + t->width)
            < (float)area.x - reach)
            continue;
        int quarters = (int)ceilf(x * 4 - 0.5f), whole = quarters >> 2;
        GlyphImage image = glyph_image(g, t->size, quarters & 3);
        if (!image.mask) continue;
        Rect at = {whole + image.left, s->at.y + image.top, image.width, image.height};
        (image.subpixel ? paint_subpixel_mask : paint_mask)(image.mask, at, s->color, pixels,
                                                            stride, area);
    }
}

static void paint_shape(const Shape *s, u32 *pixels, int stride, Rect area) {
    switch (s->kind) {
    case SHAPE_BOX: paint_box(s, pixels, stride, area); break;
    case SHAPE_SHADOW: paint_shadow(s, pixels, stride, area); break;
    case SHAPE_TEXT: paint_text(s, pixels, stride, area); break;
    case SHAPE_ICON: {
        const u8 *mask = icon_mask(s->icon, s->at.w);
        if (mask) paint_mask(mask, s->at, s->color, pixels, stride, area);
        break;
    }
    }
}

// ---- finding what changed

static u64 stir(u64 h, u64 value) {
    h = (h ^ value) * 0x9e3779b97f4a7c15ull;
    return h ^ h >> 32;
}
static u64 pair(int a, int b) {
    return (u64)(u32)a << 32 | (u32)b;
}
static u64 hash_shape(const Shape *s) {
    struct {
        float radius, x;
    } fractions = {s->radius, s->x};
    u64 bits, h = stir((u64)s->kind + 1, s->text ? s->text->key + text_subpixel() : (u64)s->icon);
    memcpy(&bits, &fractions, sizeof bits);
    h = stir(h, bits);
    h = stir(h, pair(s->area.x, s->area.y));
    h = stir(h, pair(s->area.w, s->area.h));
    h = stir(h, pair(s->at.x, s->at.y));
    h = stir(h, pair(s->at.w, s->at.h));
    h = stir(h, (u64)s->color << 32 | s->border);
    h = stir(h, pair(s->start, s->end));
    return stir(h, (u64)s->border_width);
}

static void hash_tiles(Canvas *c) {
    memset(c->tiles, 0, (size_t)(c->columns * c->rows) * sizeof(u64));
    for (size_t i = 0; i < c->shape_count; i++) {
        const Shape *s = &c->shapes[i];
        u64 h = hash_shape(s);
        for (int row = s->area.y / TILE; row <= (s->area.y + s->area.h - 1) / TILE; row++) {
            for (int column = s->area.x / TILE; column <= (s->area.x + s->area.w - 1) / TILE;
                 column++) {
                u64 *tile = &c->tiles[row * c->columns + column];
                *tile = stir(*tile, h);
            }
        }
    }
}

static Rect tile_area(const Canvas *c, int column, int row, int count) {
    Rect r = {column * TILE, row * TILE, count * TILE, TILE};
    return rect_intersect(r, (Rect){0, 0, c->width, c->height});
}

// Joins changed tiles into runs, and equal runs below each other into one rectangle.
static size_t find_changes(Canvas *c, bool everything) {
    if (everything) {
        c->changed[0] = (Rect){0, 0, c->width, c->height};
        return 1;
    }
    size_t count = 0;
    for (int row = 0; row < c->rows; row++) {
        const u64 *now = c->tiles + row * c->columns, *before = c->last_tiles + row * c->columns;
        for (int column = 0; column < c->columns; column++) {
            int run = 0;
            while (column + run < c->columns && now[column + run] != before[column + run])
                run++;
            if (!run) continue;
            Rect r = tile_area(c, column, row, run);
            column += run;
            size_t i = 0;
            while (i < count
                   && !(c->changed[i].x == r.x && c->changed[i].w == r.w
                        && c->changed[i].y + c->changed[i].h == r.y))
                i++;
            if (i < count)
                c->changed[i].h += r.h;
            else
                c->changed[count++] = r;
        }
    }
    return count;
}

// Whether nothing drawn before this shape can be seen in the area.
static bool hides(const Shape *s, Rect area) {
    if (s->kind != SHAPE_BOX || s->color >> 24 != 255) return false;
    Rect inner = rect_intersect(rect_inset(s->at, s->border_width, s->border_width), s->area);
    int round = (int)ceilf(s->radius);
    return rect_covers(rect_intersect(inner, rect_inset(s->at, round, 0)), area)
           || rect_covers(rect_intersect(inner, rect_inset(s->at, 0, round)), area);
}

static void paint_area(const Canvas *c, u32 *pixels, int stride, Rect area) {
    size_t first = c->shape_count;
    while (first && !hides(&c->shapes[first - 1], area))
        first--;
    if (first)
        first--;
    else
        for (int y = area.y; y < area.y + area.h; y++)
            memset(pixels + (size_t)y * (size_t)stride + area.x, 0, (size_t)area.w * 4);
    for (size_t i = first; i < c->shape_count; i++) {
        Rect part = rect_intersect(c->shapes[i].area, area);
        if (part.w && part.h) paint_shape(&c->shapes[i], pixels, stride, part);
    }
}

const Rect *draw_end(Canvas *c, u32 *pixels, int stride, bool everything, size_t *count) {
    hash_tiles(c);
    *count = c->width && c->height ? find_changes(c, everything || c->resized) : 0;
    c->resized = false;
    for (size_t i = 0; i < *count; i++)
        paint_area(c, pixels, stride, c->changed[i]);
    u64 *shown = c->tiles;
    c->tiles = c->last_tiles;
    c->last_tiles = shown;
    return c->changed;
}
