#include "glyf.h"
#include "sfnt.h"
#include "variations.h"

#define MAX_POINTS 20000
#define MAX_COMPONENTS 128 // in one composite glyph, nested ones included
#define MAX_DEPTH 8        // of composite glyphs made of composite glyphs

// Number of contours and the glyph's box.
enum { GLYPH_HEADER_SIZE = 10 };

static FontTable find_glyph(const Font *f, u32 glyph) {
    if (glyph >= (u32)f->glyph_count) return (FontTable){0};
    u64 loca = f->glyf.loca.offset;
    u32 start, end;
    if (f->glyf.long_loca) {
        start = read_u32(f, loca + 4 * (u64)glyph);
        end = read_u32(f, loca + 4 * (u64)glyph + 4);
    } else {
        start = 2 * read_u16(f, loca + 2 * (u64)glyph);
        end = 2 * read_u16(f, loca + 2 * (u64)glyph + 2);
    }
    bool usable = end > start && end <= f->glyf.table.length && end - start >= GLYPH_HEADER_SIZE;
    return usable ? (FontTable){f->glyf.table.offset + start, end - start} : (FontTable){0};
}

static GlyphPoints new_points(Arena *a, int count) {
    return (GlyphPoints){NEW_ARRAY(a, GlyphPoint, count + PHANTOM_COUNT), count};
}

// ---- simple glyphs

enum {
    ON_CURVE_POINT = 0x01,
    X_SHORT_VECTOR = 0x02,
    Y_SHORT_VECTOR = 0x04,
    REPEAT_FLAG = 0x08,
    // With a short vector: it is positive. Without: the coordinate is that of the point before.
    X_IS_SAME = 0x10,
    Y_IS_SAME = 0x20
};

static u64 read_flags(const Font *f, u64 at, u64 end, u8 *flags, int count) {
    for (int i = 0; i < count && at < end;) {
        u8 flag = (u8)read_u8(f, at++);
        int repeats = flag & REPEAT_FLAG ? (int)read_u8(f, at++) : 0;
        for (int j = 0; j <= repeats && i < count; j++)
            flags[i++] = flag;
    }
    return at;
}

// How far one coordinate is from that of the point before. Moves `at` past it.
static int read_step(const Font *f, u64 *at, bool is_short, bool is_same) {
    if (is_short) {
        int step = (int)read_u8(f, (*at)++);
        return is_same ? step : -step;
    }
    if (is_same) return 0;
    *at += 2;
    return read_i16(f, *at - 2);
}

static GlyphPoints read_simple_glyph(const Font *f, FontTable data, int contours, Arena *a) {
    u64 at = (u64)data.offset + GLYPH_HEADER_SIZE, end = data.offset + (u64)data.length;
    int count = (int)read_u16(f, at + 2 * (u64)(contours - 1)) + 1;
    if (count > MAX_POINTS) return (GlyphPoints){0};
    GlyphPoints points = new_points(a, count);
    for (int i = 0; i < contours; i++, at += 2) {
        int last = (int)read_u16(f, at);
        if (last < count) points.at[last].ends_contour = true;
    }
    at += 2 + read_u16(f, at); // the hinting program

    u8 *flags = arena_alloc(a, (size_t)count);
    at = read_flags(f, at, end, flags, count);
    for (int i = 0, x = 0; i < count; i++) {
        x += read_step(f, &at, flags[i] & X_SHORT_VECTOR, flags[i] & X_IS_SAME);
        points.at[i].x = (float)x;
        points.at[i].on_curve = flags[i] & ON_CURVE_POINT;
    }
    for (int i = 0, y = 0; i < count; i++) {
        y += read_step(f, &at, flags[i] & Y_SHORT_VECTOR, flags[i] & Y_IS_SAME);
        points.at[i].y = (float)y;
    }
    return points;
}

static GlyphPoint halfway(const GlyphPoint *a, const GlyphPoint *b) {
    return (GlyphPoint){.x = 0.5f * (a->x + b->x), .y = 0.5f * (a->y + b->y), .on_curve = true};
}

// Points that are not on the curve control it. Between two of those there is a point on the curve
// that the font leaves out, halfway.
static void trace_contour(Outline *out, const GlyphPoint *p, int count) {
    if (count < 2) return;
    int first = 0;
    while (first < count && !p[first].on_curve)
        first++;
    bool all_off = first == count;
    GlyphPoint start = all_off ? halfway(&p[0], &p[count - 1]) : p[first];
    int next = all_off ? 0 : first + 1, left = all_off ? count : count - 1;

    outline_move(out, start.x, start.y);
    const GlyphPoint *control = NULL;
    for (; left > 0; left--, next++) {
        const GlyphPoint *point = &p[next % count];
        if (point->on_curve && control) {
            outline_quad(out, control->x, control->y, point->x, point->y);
            control = NULL;
        } else if (point->on_curve) {
            outline_line(out, point->x, point->y);
        } else {
            if (control) {
                GlyphPoint between = halfway(control, point);
                outline_quad(out, control->x, control->y, between.x, between.y);
            }
            control = point;
        }
    }
    if (control) outline_quad(out, control->x, control->y, start.x, start.y);
}

static void trace_simple_glyph(const Font *f, u32 glyph, FontTable data, int contours,
                               Outline *out) {
    GlyphPoints points = read_simple_glyph(f, data, contours, out->arena);
    if (!points.count) return;
    apply_variations(f, glyph, points, true, out->arena);
    for (int first = 0, i = 0; i < points.count; i++) {
        if (!points.at[i].ends_contour) continue;
        trace_contour(out, points.at + first, i + 1 - first);
        first = i + 1;
    }
}

// ---- composite glyphs

enum {
    ARGS_ARE_WORDS = 0x0001,
    ARGS_ARE_XY_VALUES = 0x0002,
    WE_HAVE_A_SCALE = 0x0008,
    MORE_COMPONENTS = 0x0020,
    WE_HAVE_X_AND_Y_SCALE = 0x0040,
    WE_HAVE_A_TWO_BY_TWO = 0x0080
};

// A glyph, and the matrix that every point of it goes through before it is moved to its place.
typedef struct {
    u32 glyph;
    // xy says how much of x goes into y.
    float xx, xy, yx, yy;
} Component;

// Moves `at` past the matrix.
static Component read_matrix(const Font *f, u64 *at, u32 flags, u32 glyph) {
    Component c = {.glyph = glyph, .xx = 1, .yy = 1};
    if (flags & WE_HAVE_A_SCALE) {
        c.xx = c.yy = read_f2dot14(f, *at);
        *at += 2;
    } else if (flags & WE_HAVE_X_AND_Y_SCALE) {
        c.xx = read_f2dot14(f, *at);
        c.yy = read_f2dot14(f, *at + 2);
        *at += 4;
    } else if (flags & WE_HAVE_A_TWO_BY_TWO) {
        c.xx = read_f2dot14(f, *at);
        c.xy = read_f2dot14(f, *at + 2);
        c.yx = read_f2dot14(f, *at + 4);
        c.yy = read_f2dot14(f, *at + 6);
        *at += 8;
    }
    return c;
}

// `components` and `places` have room for MAX_COMPONENTS. The places are points, so that variations
// can move them. Returns how many there are.
static int read_components(const Font *f, FontTable data, Component *components,
                           GlyphPoint *places) {
    u64 at = (u64)data.offset + GLYPH_HEADER_SIZE, end = data.offset + (u64)data.length;
    int count = 0;
    u32 flags = MORE_COMPONENTS;
    while (flags & MORE_COMPONENTS && count < MAX_COMPONENTS && at + 4 <= end) {
        flags = read_u16(f, at);
        u32 glyph = read_u16(f, at + 2);
        bool words = flags & ARGS_ARE_WORDS;
        at += 4;
        // Otherwise two points are to be laid on each other, which no current font uses.
        if (flags & ARGS_ARE_XY_VALUES) {
            places[count].x = (float)(words ? read_i16(f, at) : read_i8(f, at));
            places[count].y = (float)(words ? read_i16(f, at + 2) : read_i8(f, at + 1));
        }
        at += words ? 4 : 2;
        components[count++] = read_matrix(f, &at, flags, glyph);
    }
    return count;
}

// The segments from number `first` on.
static void transform(Outline *out, int first, const Component *c, const GlyphPoint *place) {
    for (int i = first; i < out->count; i++) {
        Segment *segment = &out->at[i];
        for (int p = 0; p < segment_points(segment->kind); p++) {
            float x = segment->x[p], y = segment->y[p];
            segment->x[p] = c->xx * x + c->yx * y + place->x;
            segment->y[p] = c->xy * x + c->yy * y + place->y;
        }
    }
}

// `budget`: how many more glyphs may be used, so that a damaged font cannot keep us forever.
static void trace_glyph(const Font *f, u32 glyph, Outline *out, int depth, int *budget);

static void trace_composite_glyph(const Font *f, u32 glyph, FontTable data, Outline *out, int depth,
                                  int *budget) {
    Component *components = NEW_ARRAY(out->arena, Component, MAX_COMPONENTS);
    GlyphPoints places = new_points(out->arena, MAX_COMPONENTS);
    places.count = read_components(f, data, components, places.at);
    apply_variations(f, glyph, places, false, out->arena);
    for (int i = 0; i < places.count; i++) {
        int first = out->count;
        trace_glyph(f, components[i].glyph, out, depth + 1, budget);
        transform(out, first, &components[i], &places.at[i]);
    }
}

static void trace_glyph(const Font *f, u32 glyph, Outline *out, int depth, int *budget) {
    FontTable data = find_glyph(f, glyph);
    if (!data.length || depth > MAX_DEPTH || --*budget < 0) return;
    int contours = read_i16(f, data.offset);
    if (contours < 0)
        trace_composite_glyph(f, glyph, data, out, depth, budget);
    else if (contours > 0)
        trace_simple_glyph(f, glyph, data, contours, out);
}

// ---- for other files

bool glyf_outline(const Font *f, u32 glyph, Outline *out) {
    int budget = MAX_COMPONENTS;
    trace_glyph(f, glyph, out, 0, &budget);
    return out->count > 1;
}

GlyphPoints glyf_movable_points(const Font *f, u32 glyph, Arena *a) {
    FontTable data = find_glyph(f, glyph);
    int contours = data.length ? read_i16(f, data.offset) : 0;
    if (contours > 0) {
        GlyphPoints points = read_simple_glyph(f, data, contours, a);
        if (points.count) return points;
    } else if (contours < 0) {
        GlyphPoints places = new_points(a, MAX_COMPONENTS);
        Component *components = NEW_ARRAY(a, Component, MAX_COMPONENTS);
        places.count = read_components(f, data, components, places.at);
        return places;
    }
    return new_points(a, 0);
}
