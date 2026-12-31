#include "font.h"
#include "base/text.h"
#include <math.h>
#include <string.h>

#define MAX_COMPONENTS 128 // in one composite glyph, nested ones included
#define MAX_POINTS 20000
#define MAX_DEPTH 8
#define MAX_AXES 16

// ---- reading

static u32 read8(const Font *f, u64 at) {
    return at < f->data.len ? f->data.ptr[at] : 0;
}
static u32 read16(const Font *f, u64 at) {
    if (at + 2 > f->data.len) return 0;
    const u8 *p = f->data.ptr + at;
    return (u32)p[0] << 8 | p[1];
}
static int read_i16(const Font *f, u64 at) {
    return (i16)read16(f, at);
}
static u32 read32(const Font *f, u64 at) {
    return read16(f, at) << 16 | read16(f, at + 2);
}

#define TAG(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))

static FontTable find_table(const Font *f, u32 directory, u32 tag) {
    u32 count = read16(f, directory + 4);
    for (u32 i = 0; i < count; i++) {
        u64 record = (u64)directory + 12 + 16 * i;
        if (read32(f, record) != tag) continue;
        u32 offset = read32(f, record + 8), length = read32(f, record + 12);
        if (offset >= f->data.len) break;
        return (FontTable){offset, (u32)MIN(length, f->data.len - offset)};
    }
    return (FontTable){0, 0};
}

// ---- character map

// The best Unicode map: format 12 holds every character, format 4 the first 65536.
static void choose_cmap(Font *f, FontTable cmap) {
    u32 count = MIN(read16(f, cmap.offset + 2), 64);
    for (u32 i = 0; i < count; i++) {
        u32 record = cmap.offset + 4 + 8 * i, platform = read16(f, record),
            encoding = read16(f, record + 2);
        bool unicode = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
        u32 at = cmap.offset + read32(f, record + 4);
        int format = (int)read16(f, at);
        if (unicode && (format == 4 || format == 12) && format > f->cmap_format) {
            f->cmap = at;
            f->cmap_format = format;
        }
    }
}

static u32 lookup_format4(const Font *f, u32 c) {
    if (c > 0xffff) return 0;
    u32 doubled = read16(f, f->cmap + 6) & ~1u; // segment count times two
    u64 ends = (u64)f->cmap + 14, starts = ends + doubled + 2, deltas = starts + doubled,
        ranges = deltas + doubled;
    u32 low = 0, high = doubled / 2;
    while (low < high) {
        u32 middle = (low + high) / 2;
        if (read16(f, ends + 2 * middle) < c)
            low = middle + 1;
        else
            high = middle;
    }
    u32 start = read16(f, starts + 2 * low);
    if (low >= doubled / 2 || c < start) return 0;
    u32 delta = read16(f, deltas + 2 * low), range = read16(f, ranges + 2 * low);
    if (!range) return (c + delta) & 0xffff;
    u32 glyph = read16(f, ranges + 2 * low + range + 2 * (c - start));
    return glyph ? (glyph + delta) & 0xffff : 0;
}

static u32 lookup_format12(const Font *f, u32 c) {
    u32 low = 0, high = MIN(read32(f, f->cmap + 12), 0x110000);
    while (low < high) {
        u32 middle = (low + high) / 2;
        u64 group = (u64)f->cmap + 16 + 12 * (u64)middle;
        if (c < read32(f, group))
            high = middle;
        else if (c > read32(f, group + 4))
            low = middle + 1;
        else
            return read32(f, group + 8) + (c - read32(f, group));
    }
    return 0;
}

u32 font_glyph(const Font *f, u32 codepoint) {
    u32 glyph = f->cmap_format == 12  ? lookup_format12(f, codepoint)
                : f->cmap_format == 4 ? lookup_format4(f, codepoint)
                                      : 0;
    return glyph < (u32)f->glyph_count ? glyph : 0;
}

// ---- kerning

// Position of the glyph in an OpenType coverage table, or -1.
static int coverage_index(const Font *f, u32 table, u32 glyph) {
    u32 format = read16(f, table), low = 0, high = read16(f, table + 2);
    u32 size = format == 1 ? 2 : 6;
    while (low < high) {
        u32 middle = (low + high) / 2, at = table + 4 + size * middle;
        u32 first = read16(f, at), last = format == 1 ? first : read16(f, at + 2);
        if (glyph < first)
            high = middle;
        else if (glyph > last)
            low = middle + 1;
        else
            return (int)(format == 1 ? middle : read16(f, at + 4) + glyph - first);
    }
    return -1;
}

static u32 glyph_class(const Font *f, u32 table, u32 glyph) {
    if (read16(f, table) == 1) {
        u32 first = read16(f, table + 2), count = read16(f, table + 4);
        return glyph >= first && glyph - first < count ? read16(f, table + 6 + 2 * (glyph - first))
                                                       : 0;
    }
    u32 low = 0, high = read16(f, table + 2);
    while (low < high) {
        u32 middle = (low + high) / 2, at = table + 4 + 6 * middle;
        if (glyph < read16(f, at))
            high = middle;
        else if (glyph > read16(f, at + 2))
            low = middle + 1;
        else
            return read16(f, at + 4);
    }
    return 0;
}

// A value record holds one number per bit of its format, lowest bit first. The third bit is the
// advance.
static int advance_in_value(const Font *f, u32 at, u32 format) {
    return format & 4 ? read_i16(f, at + 2 * (u32)__builtin_popcount(format & 3)) : 0;
}

// Pair adjustment: listed pairs (format 1) or classes of glyphs (format 2). Returns whether the
// search is over.
static bool pair_adjustment(const Font *f, u32 table, u32 left, u32 right, int *advance) {
    int covered = coverage_index(f, table + read16(f, table + 2), left);
    if (covered < 0) return false;
    u32 format1 = read16(f, table + 4), format2 = read16(f, table + 6);
    u32 value_size = 2 * (u32)(__builtin_popcount(format1) + __builtin_popcount(format2));
    if (read16(f, table) == 2) {
        u32 class1 = glyph_class(f, table + read16(f, table + 8), left),
            class2 = glyph_class(f, table + read16(f, table + 10), right);
        u32 count1 = read16(f, table + 12), count2 = read16(f, table + 14);
        u32 record = table + 16 + (class1 * count2 + class2) * value_size;
        if (class1 < count1 && class2 < count2) *advance = advance_in_value(f, record, format1);
        return true;
    }
    if ((u32)covered >= read16(f, table + 8)) return false;
    u32 set = table + read16(f, table + 10 + 2 * (u32)covered), low = 0, high = read16(f, set);
    while (low < high) {
        u32 middle = (low + high) / 2, at = set + 2 + middle * (2 + value_size),
            second = read16(f, at);
        if (second == right) {
            *advance = advance_in_value(f, at + 2, format1);
            return true;
        }
        if (right < second)
            high = middle;
        else
            low = middle + 1;
    }
    return false;
}

enum { LOOKUP_PAIR = 2, LOOKUP_EXTENSION = 9 };

static int lookup_kerning(const Font *f, u32 lookup, u32 left, u32 right) {
    u32 type = read16(f, lookup), count = read16(f, lookup + 4);
    int advance = 0;
    for (u32 i = 0; i < count; i++) {
        u32 table = lookup + read16(f, lookup + 6 + 2 * i), kind = type;
        if (type == LOOKUP_EXTENSION) {
            kind = read16(f, table + 2);
            table += read32(f, table + 4);
        }
        if (kind == LOOKUP_PAIR && pair_adjustment(f, table, left, right, &advance)) break;
    }
    return advance;
}

static void find_gpos_kerning(Font *f, FontTable gpos) {
    u32 features = gpos.offset + read16(f, gpos.offset + 6),
        lookups = gpos.offset + read16(f, gpos.offset + 8);
    u32 count = read16(f, features);
    for (u32 i = 0; i < count; i++) {
        if (read32(f, features + 2 + 6 * i) != TAG('k', 'e', 'r', 'n')) continue;
        u32 feature = features + read16(f, features + 6 + 6 * i),
            used = MIN(read16(f, feature + 2), COUNT(f->gpos_lookups));
        for (u32 j = 0; j < used; j++) {
            u32 lookup = lookups + read16(f, lookups + 2 + 2 * read16(f, feature + 4 + 2 * j));
            bool known = false; // the same lookup serves many languages
            for (int k = 0; k < f->gpos_lookup_count; k++)
                known |= f->gpos_lookups[k] == lookup;
            if (!known && f->gpos_lookup_count < (int)COUNT(f->gpos_lookups))
                f->gpos_lookups[f->gpos_lookup_count++] = lookup;
        }
    }
}

static void find_old_kerning(Font *f, FontTable kern) {
    u32 table = kern.offset + 4, format = read16(f, table + 4) >> 8;
    if (kern.length < 18 || read16(f, kern.offset) != 0 || format != 0) return;
    f->kern_count = read16(f, table + 6);
    f->kern_pairs = table + 14;
}

float font_kerning(const Font *f, u32 left, u32 right) {
    int total = 0;
    for (int i = 0; i < f->gpos_lookup_count; i++)
        total += lookup_kerning(f, f->gpos_lookups[i], left, right);
    if (f->gpos_lookup_count) return (float)total;
    u32 low = 0, high = f->kern_count, wanted = left << 16 | right;
    while (low < high) {
        u32 middle = (low + high) / 2, at = f->kern_pairs + 6 * middle, pair = read32(f, at);
        if (pair == wanted) return (float)read_i16(f, at + 4);
        if (wanted < pair)
            high = middle;
        else
            low = middle + 1;
    }
    return 0;
}

// ---- outlines

static void add_segment(Outline *o, Segment s) {
    if (o->count == o->room) {
        int room = o->room ? 2 * o->room : 64;
        Segment *grown = NEW_ARRAY(o->arena, Segment, room);
        if (o->count) memcpy(grown, o->at, sizeof(Segment) * (size_t)o->count);
        o->at = grown;
        o->room = room;
    }
    o->at[o->count++] = s;
}
static void outline_move(Outline *o, float x, float y) {
    add_segment(o, (Segment){SEGMENT_MOVE, {x}, {y}});
}
static void outline_line(Outline *o, float x, float y) {
    add_segment(o, (Segment){SEGMENT_LINE, {x}, {y}});
}
static void outline_quad(Outline *o, float cx, float cy, float x, float y) {
    add_segment(o, (Segment){SEGMENT_QUAD, {cx, x}, {cy, y}});
}

FontBox outline_box(const Outline *o) {
    FontBox b = {1e9f, 1e9f, -1e9f, -1e9f};
    for (int i = 0; i < o->count; i++) {
        const Segment *s = &o->at[i];
        int points = s->kind == SEGMENT_CUBIC ? 3 : s->kind == SEGMENT_QUAD ? 2 : 1;
        for (int p = 0; p < points; p++) {
            b.x0 = MIN(b.x0, s->x[p]);
            b.y0 = MIN(b.y0, s->y[p]);
            b.x1 = MAX(b.x1, s->x[p]);
            b.y1 = MAX(b.y1, s->y[p]);
        }
    }
    return b;
}

// ---- glyf

typedef struct {
    float x, y;
    bool on_curve, ends_contour;
} Point;
typedef struct {
    Point *at;
    int count;
} Points; // followed in memory by the four phantom points that carry the width

enum { PHANTOM_POINTS = 4 };
enum {
    POINT_ON_CURVE = 1,
    POINT_X_SHORT = 2,
    POINT_Y_SHORT = 4,
    POINT_REPEAT = 8,
    POINT_X_SAME = 16,
    POINT_Y_SAME = 32
};

static FontTable glyph_data(const Font *f, u32 glyph) {
    if (glyph >= (u32)f->glyph_count) return (FontTable){0, 0};
    u32 start, end;
    if (f->long_loca) {
        start = read32(f, f->loca.offset + 4 * (u64)glyph);
        end = read32(f, f->loca.offset + 4 * (u64)glyph + 4);
    } else {
        start = 2 * read16(f, f->loca.offset + 2 * (u64)glyph);
        end = 2 * read16(f, f->loca.offset + 2 * (u64)glyph + 2);
    }
    if (end <= start || end > f->glyf.length || end - start < 10) return (FontTable){0, 0};
    return (FontTable){f->glyf.offset + start, end - start};
}

// One axis of the points. The flags say whether a step is one byte, two bytes or none.
static u64 read_steps(const Font *f, u64 at, const u8 *flags, Points points, bool vertical) {
    int short_step = vertical ? POINT_Y_SHORT : POINT_X_SHORT,
        same = vertical ? POINT_Y_SAME : POINT_X_SAME, value = 0;
    for (int i = 0; i < points.count; i++) {
        if (flags[i] & short_step) {
            int step = (int)read8(f, at++);
            value += flags[i] & same ? step : -step;
        } else if (!(flags[i] & same)) {
            value += read_i16(f, at);
            at += 2;
        }
        if (vertical)
            points.at[i].y = (float)value;
        else
            points.at[i].x = (float)value;
    }
    return at;
}

static Points read_simple_glyph(const Font *f, FontTable glyph, int contours, Arena *a) {
    Points points = {0};
    u64 at = (u64)glyph.offset + 10, last = glyph.offset + (u64)glyph.length;
    int count = (int)read16(f, at + 2 * (u64)(contours - 1)) + 1;
    if (count > MAX_POINTS) return points;
    points = (Points){NEW_ARRAY(a, Point, count + PHANTOM_POINTS), count};
    for (int i = 0; i < contours; i++) {
        int end = (int)read16(f, at + 2 * (u64)i);
        if (end < count) points.at[end].ends_contour = true;
    }
    at += 2 * (u64)contours;
    at += 2 + read16(f, at); // skips the hinting program
    u8 *flags = arena_alloc(a, (size_t)count);
    for (int i = 0; i < count && at < last;) {
        u8 flag = (u8)read8(f, at++);
        int repeats = flag & POINT_REPEAT ? (int)read8(f, at++) : 0;
        for (int j = 0; j <= repeats && i < count; j++)
            flags[i++] = flag;
    }
    for (int i = 0; i < count; i++)
        points.at[i].on_curve = flags[i] & POINT_ON_CURVE;
    at = read_steps(f, at, flags, points, false);
    read_steps(f, at, flags, points, true);
    return points;
}

// Between two off-curve points there is an implied on-curve point halfway.
static void trace_contour(Outline *o, const Point *p, int count) {
    if (count < 2) return;
    int first = 0;
    while (first < count && !p[first].on_curve)
        first++;
    Point start = first < count ? p[first]
                                : (Point){.x = 0.5f * (p[0].x + p[count - 1].x),
                                          .y = 0.5f * (p[0].y + p[count - 1].y)};
    if (first == count)
        first = -1; // no on-curve point at all: starts between the last and the first
    outline_move(o, start.x, start.y);
    const Point *control = NULL;
    int steps = first < 0 ? count : count - 1;
    for (int i = 1; i <= steps; i++) {
        const Point *next = &p[(first + i) % count];
        if (next->on_curve) {
            if (control)
                outline_quad(o, control->x, control->y, next->x, next->y);
            else
                outline_line(o, next->x, next->y);
            control = NULL;
        } else {
            if (control)
                outline_quad(o, control->x, control->y, 0.5f * (control->x + next->x),
                             0.5f * (control->y + next->y));
            control = next;
        }
    }
    if (control) outline_quad(o, control->x, control->y, start.x, start.y);
}

// ---- glyf variations

// The variations of a glyph are a list of "tuples". Each has a place on the axes where it applies
// fully (its peak), a range around that place where it fades out, and a shift for some or all of
// the points.
enum { TUPLES_SHARE_POINTS = 0x8000, TUPLES_COUNT = 0x0fff };
enum {
    TUPLE_OWN_PEAK = 0x8000,
    TUPLE_HAS_RANGE = 0x4000,
    TUPLE_OWN_POINTS = 0x2000,
    TUPLE_SHARED_PEAK = 0x0fff
};

// Where the glyph's tuples start. 0: it looks the same at every weight.
static u32 find_tuples(const Font *f, u32 glyph) {
    u32 gvar = f->gvar.offset, offsets = gvar + 20;
    if (!f->gvar.length || glyph >= read16(f, gvar + 12)) return 0;
    bool wide = read16(f, gvar + 14) & 1;
    u32 start = wide ? read32(f, offsets + 4 * glyph) : 2 * read16(f, offsets + 2 * glyph);
    u32 end = wide ? read32(f, offsets + 4 * glyph + 4) : 2 * read16(f, offsets + 2 * glyph + 2);
    return end > start ? gvar + read32(f, gvar + 16) + start : 0;
}

// How much of a tuple applies at the current weight. All other axes stay at their default. `range`
// 0: from the default to the peak.
static float tuple_strength(const Font *f, u32 peak, u32 range) {
    float strength = 1;
    for (int axis = 0; axis < f->axis_count; axis++) {
        float top = (float)read_i16(f, peak + 2 * (u32)axis) / 16384,
              at = axis == f->weight_axis ? f->weight_position : 0;
        if (top == 0) continue;
        float start = MIN(top, 0), end = MAX(top, 0);
        if (range) {
            start = (float)read_i16(f, range + 2 * (u32)axis) / 16384;
            end = (float)read_i16(f, range + 2 * (u32)(f->axis_count + axis)) / 16384;
        }
        if (at == top) continue;
        if (at <= start || at >= end) return 0;
        strength *= at < top ? (at - start) / (top - start) : (end - at) / (end - top);
    }
    return strength;
}

typedef struct {
    u16 *at;
    int count;
} PointNumbers;

static void list_all_points(PointNumbers *numbers, int all) {
    for (int i = 0; i < all; i++)
        numbers->at[i] = (u16)i;
    numbers->count = all;
}

// Run-length packed. A count of 0 stands for all points.
static u64 read_point_numbers(const Font *f, u64 at, PointNumbers *numbers, int all) {
    int count = (int)read8(f, at++), number = 0, n = 0;
    if (count & 0x80) count = (count & 0x7f) << 8 | (int)read8(f, at++);
    if (!count)
        list_all_points(numbers, all);
    else
        numbers->count = MIN(count, all);
    while (count && n < numbers->count) {
        u32 control = read8(f, at++);
        for (u32 run = 0; run <= (control & 0x7f) && n < numbers->count; run++) {
            number += (int)(control & 0x80 ? read16(f, at) : read8(f, at));
            at += control & 0x80 ? 2 : 1;
            numbers->at[n++] = (u16)number;
        }
    }
    return at;
}

typedef struct {
    float x, y;
    bool set;
} Shift;

// One axis of the shifts, in the order of `numbers` and run-length packed as well.
static u64 read_shifts(const Font *f, u64 at, PointNumbers numbers, float strength, Shift *shifts,
                       int all, bool vertical) {
    for (int n = 0; n < numbers.count;) {
        u32 control = read8(f, at++);
        for (u32 run = 0; run <= (control & 0x3f) && n < numbers.count; run++, n++) {
            float delta = 0;
            if (!(control & 0x80)) {
                delta = control & 0x40 ? (float)read_i16(f, at) : (float)(int8_t)read8(f, at);
                at += control & 0x40 ? 2 : 1;
            }
            int point = numbers.at[n];
            if (point >= all) continue;
            if (vertical)
                shifts[point].y = delta * strength;
            else
                shifts[point].x = delta * strength;
            shifts[point].set = true;
        }
    }
    return at;
}

static float interpolate(float at, float from, float to, float shift_from, float shift_to) {
    if (from > to) {
        float t = from;
        from = to;
        to = t;
        t = shift_from;
        shift_from = shift_to;
        shift_to = t;
    }
    if (from == to) return shift_from == shift_to ? shift_from : 0;
    if (at <= from) return shift_from;
    if (at >= to) return shift_to;
    return shift_from + (shift_to - shift_from) * (at - from) / (to - from);
}

// Points that a variation does not mention follow their neighbours on the same contour that it
// does.
static void fill_contour_shifts(const Point *p, Shift *s, int count) {
    int first = 0;
    while (first < count && !s[first].set)
        first++;
    if (first == count) return;
    int before = first;
    for (int step = 1; step <= count; step++) {
        int i = (first + step) % count;
        if (!s[i].set) continue;
        for (int j = (before + 1) % count; j != i; j = (j + 1) % count) {
            s[j].x = interpolate(p[j].x, p[before].x, p[i].x, s[before].x, s[i].x);
            s[j].y = interpolate(p[j].y, p[before].y, p[i].y, s[before].y, s[i].y);
        }
        before = i;
    }
}

// Moves the points (phantom ones included) to where they are at the current weight. `contours`:
// whether to interpolate along contours, which composite glyphs do not have.
static void apply_variations(const Font *f, u32 glyph, Points points, bool contours, Arena *a) {
    u32 record = f->weight_position == 0 ? 0 : find_tuples(f, glyph);
    if (!record) return;
    const u32 most = 512; // far more tuples than real fonts have
    int all = points.count + PHANTOM_POINTS;
    PointNumbers shared = {NEW_ARRAY(a, u16, all), 0}, own = {NEW_ARRAY(a, u16, all), 0};
    Shift *shifts = NEW_ARRAY(a, Shift, all), *total = NEW_ARRAY(a, Shift, all);
    u32 tuples = read16(f, record), header = record + 4, axes = 2 * (u32)f->axis_count;
    u64 data = (u64)record + read16(f, record + 2);
    if (tuples & TUPLES_SHARE_POINTS)
        data = read_point_numbers(f, data, &shared, all);
    else
        list_all_points(&shared, all);
    for (u32 t = 0; t < MIN(tuples & TUPLES_COUNT, most); t++) {
        u32 size = read16(f, header), flags = read16(f, header + 2), range = 0;
        u32 peak = f->gvar.offset + read32(f, f->gvar.offset + 8)
                   + (flags & TUPLE_SHARED_PEAK) * axes;
        header += 4;
        if (flags & TUPLE_OWN_PEAK) {
            peak = header;
            header += axes;
        }
        if (flags & TUPLE_HAS_RANGE) {
            range = header;
            header += 2 * axes;
        }
        u64 at = data;
        data += size;
        float strength = tuple_strength(f, peak, range);
        if (strength == 0) continue;
        if (flags & TUPLE_OWN_POINTS) at = read_point_numbers(f, at, &own, all);
        PointNumbers numbers = flags & TUPLE_OWN_POINTS ? own : shared;
        memset(shifts, 0, sizeof(Shift) * (size_t)all);
        at = read_shifts(f, at, numbers, strength, shifts, all, false);
        read_shifts(f, at, numbers, strength, shifts, all, true);
        for (int first = 0, i = 0; contours && i < points.count; i++) {
            if (!points.at[i].ends_contour) continue;
            fill_contour_shifts(points.at + first, shifts + first, i + 1 - first);
            first = i + 1;
        }
        for (int i = 0; i < all; i++) {
            total[i].x += shifts[i].x;
            total[i].y += shifts[i].y;
        }
    }
    for (int i = 0; i < all; i++) {
        points.at[i].x += total[i].x;
        points.at[i].y += total[i].y;
    }
}

static float table_advance(const Font *f, u32 glyph) {
    if (!f->metric_count) return 0;
    return (float)read16(f, f->hmtx.offset + 4 * (u64)MIN(glyph, (u32)f->metric_count - 1));
}

// ---- glyf glyphs

enum {
    PART_WORDS = 1,
    PART_IS_OFFSET = 2,
    PART_SCALE = 8,
    PART_MORE = 32,
    PART_SCALE_XY = 64,
    PART_MATRIX = 128
};
typedef struct {
    u32 glyph;
    float a, b, c, d;
} Part; // a 2 by 2 matrix; the offset is kept in a Point so that it can vary

static float read_f2dot14(const Font *f, u64 at) {
    return (float)read_i16(f, at) / 16384;
}

static int read_parts(const Font *f, FontTable glyph, Part *parts, Point *offsets) {
    u64 at = (u64)glyph.offset + 10, end = glyph.offset + (u64)glyph.length;
    int count = 0;
    for (u32 flags = PART_MORE; flags & PART_MORE && count < MAX_COMPONENTS && at + 4 <= end;
         count++) {
        flags = read16(f, at);
        Part part = {read16(f, at + 2), 1, 0, 0, 1};
        at += 4;
        float x = 0, y = 0; // aligning two points instead is not used by current fonts
        if (flags & PART_IS_OFFSET) {
            x = flags & PART_WORDS ? (float)read_i16(f, at) : (float)(int8_t)read8(f, at);
            y = flags & PART_WORDS ? (float)read_i16(f, at + 2) : (float)(int8_t)read8(f, at + 1);
        }
        at += flags & PART_WORDS ? 4 : 2;
        if (flags & PART_SCALE) {
            part.a = part.d = read_f2dot14(f, at);
            at += 2;
        } else if (flags & PART_SCALE_XY) {
            part.a = read_f2dot14(f, at);
            part.d = read_f2dot14(f, at + 2);
            at += 4;
        } else if (flags & PART_MATRIX) {
            part.a = read_f2dot14(f, at);
            part.b = read_f2dot14(f, at + 2);
            part.c = read_f2dot14(f, at + 4);
            part.d = read_f2dot14(f, at + 6);
            at += 8;
        }
        parts[count] = part;
        offsets[count] = (Point){.x = x, .y = y};
    }
    return count;
}

static void trace_glyph(const Font *f, u32 glyph, Outline *o, int depth, int *budget);

static void trace_composite(const Font *f, u32 glyph, FontTable data, Outline *o, int depth,
                            int *budget) {
    Part *parts = NEW_ARRAY(o->arena, Part, MAX_COMPONENTS);
    Points offsets = {NEW_ARRAY(o->arena, Point, MAX_COMPONENTS + PHANTOM_POINTS), 0};
    offsets.count = read_parts(f, data, parts, offsets.at);
    apply_variations(f, glyph, offsets, false, o->arena);
    for (int i = 0; i < offsets.count; i++) {
        int first = o->count;
        trace_glyph(f, parts[i].glyph, o, depth + 1, budget);
        const Part *m = &parts[i];
        for (int s = first; s < o->count; s++) {
            Segment *segment = &o->at[s];
            for (int p = 0; p < 3; p++) {
                float x = segment->x[p], y = segment->y[p];
                segment->x[p] = m->a * x + m->c * y + offsets.at[i].x;
                segment->y[p] = m->b * x + m->d * y + offsets.at[i].y;
            }
        }
    }
}

static void trace_glyph(const Font *f, u32 glyph, Outline *o, int depth, int *budget) {
    FontTable data = glyph_data(f, glyph);
    if (!data.length || depth > MAX_DEPTH || --*budget < 0) return;
    int contours = read_i16(f, data.offset);
    if (contours < 0) {
        trace_composite(f, glyph, data, o, depth, budget);
        return;
    }
    if (!contours) return;
    Points points = read_simple_glyph(f, data, contours, o->arena);
    if (!points.count) return;
    apply_variations(f, glyph, points, true, o->arena);
    for (int first = 0, i = 0; i < points.count; i++) {
        if (!points.at[i].ends_contour) continue;
        trace_contour(o, points.at + first, i + 1 - first);
        first = i + 1;
    }
}

// Variable fonts move the width with the outline: it is the distance between the first two phantom
// points.
static float varied_advance(const Font *f, u32 glyph) {
    float advance = table_advance(f, glyph);
    FontTable data = glyph_data(f, glyph);
    Arena scratch = {0};
    Points points = {0};
    int contours = data.length ? read_i16(f, data.offset) : 0;
    if (contours > 0) {
        points = read_simple_glyph(f, data, contours, &scratch);
    } else if (contours < 0) {
        points.at = NEW_ARRAY(&scratch, Point, MAX_COMPONENTS + PHANTOM_POINTS);
        points.count = read_parts(f, data, NEW_ARRAY(&scratch, Part, MAX_COMPONENTS), points.at);
    }
    if (!points.at) points.at = NEW_ARRAY(&scratch, Point, PHANTOM_POINTS);
    Point *phantom = points.at + points.count;
    memset(phantom, 0, sizeof(Point) * PHANTOM_POINTS);
    apply_variations(f, glyph, points, false, &scratch);
    advance += phantom[1].x - phantom[0].x;
    arena_release(&scratch);
    return MAX(roundf(advance), 0);
}

float font_advance(const Font *f, u32 glyph) {
    return f->gvar.length && f->weight_position != 0 ? varied_advance(f, glyph)
                                                     : table_advance(f, glyph);
}

// ---- CFF

// An INDEX is a counted list of byte strings: count, offset size, offsets, data.
static u32 read_sized(const Font *f, u64 at, u32 size) {
    u32 value = 0;
    while (size--)
        value = value << 8 | read8(f, at++);
    return value;
}
static FontTable index_item(const Font *f, u32 index, u32 item) {
    u32 count = index ? read16(f, index) : 0, size = read8(f, index + 2);
    if (item >= count || size < 1 || size > 4) return (FontTable){0, 0};
    u64 offsets = (u64)index + 3, data = offsets + (u64)(count + 1) * size - 1;
    u32 start = read_sized(f, offsets + (u64)item * size, size),
        end = read_sized(f, offsets + (u64)(item + 1) * size, size);
    if (end <= start || data + end > f->data.len) return (FontTable){0, 0};
    return (FontTable){(u32)(data + start), end - start};
}
static u32 index_end(const Font *f, u32 index) {
    u32 count = read16(f, index), size = read8(f, index + 2);
    if (!count) return index + 2;
    return index + 2 + (count + 1) * size + read_sized(f, (u64)index + 3 + (u64)count * size, size);
}

// The integers that DICTs and glyph programs write alike. `b` is the first byte: 28, or 32 to 254.
// Moves `at` past the rest.
static int cff_integer(const Font *f, u32 b, u64 *at) {
    if (b == 28) {
        *at += 2;
        return read_i16(f, *at - 2);
    }
    if (b <= 246) return (int)b - 139;
    int low = (int)read8(f, (*at)++);
    return b <= 250 ? ((int)b - 247) * 256 + low + 108 : -((int)b - 251) * 256 - low - 108;
}

// Finds one operator in a DICT and returns its first operands as whole numbers. Two-byte operators
// are 0x0c00 | second byte.
static int dict_find(const Font *f, FontTable dict, u32 wanted, int *values, int room) {
    int stack[48], depth = 0;
    for (u64 at = dict.offset, end = dict.offset + (u64)dict.length; at < end;) {
        u32 b = read8(f, at++);
        if (b <= 21) {
            u32 op = b == 12 ? 0x0c00 | read8(f, at++) : b;
            if (op == wanted) {
                for (int i = 0; i < MIN(depth, room); i++)
                    values[i] = stack[i];
                return depth;
            }
            depth = 0;
            continue;
        }
        int value = 0;
        if (b == 29) {
            value = (int)read32(f, at);
            at += 4;
        } else if (b == 30)
            while (at < end && (read8(f, at++) & 15) != 15)
                continue; // a decimal fraction, which nothing here needs
        else if (b < 255)
            value = cff_integer(f, b, &at);
        if (depth < (int)COUNT(stack)) stack[depth++] = value;
    }
    return 0;
}

enum {
    DICT_CHARSTRINGS = 17,
    DICT_PRIVATE = 18,
    DICT_SUBRS = 19,
    DICT_FD_ARRAY = 0x0c24,
    DICT_FD_SELECT = 0x0c25
};

// The subroutines that belong to the font (or font part) that this DICT describes. 0: none.
static u32 local_subrs(const Font *f, FontTable dict) {
    int private[2], subrs;
    if (dict_find(f, dict, DICT_PRIVATE, private, 2) < 2 || private[0] <= 0 || private[1] <= 0)
        return 0;
    u64 start = (u64)f->cff.offset + (u32) private[1];
    if (start + (u32) private[0] > f->data.len) return 0;
    if (!dict_find(f, (FontTable){(u32)start, (u32) private[0]}, DICT_SUBRS, &subrs, 1)
        || subrs <= 0)
        return 0;
    return (u32)start + (u32)subrs;
}

static bool cff_open(Font *f) {
    u32 names = f->cff.offset + read8(f, f->cff.offset + 2);
    u32 dicts = index_end(f, names), strings = index_end(f, dicts);
    FontTable top = index_item(f, dicts, 0);
    int value;
    if (read8(f, f->cff.offset) != 1 || !dict_find(f, top, DICT_CHARSTRINGS, &value, 1)
        || value <= 0)
        return false;
    f->cff_at.glyphs = f->cff.offset + (u32)value;
    f->cff_at.global_subrs = index_end(f, strings);
    f->cff_at.local_subrs = local_subrs(f, top);
    if (dict_find(f, top, DICT_FD_ARRAY, &value, 1) && value > 0)
        f->cff_at.fd_array = f->cff.offset + (u32)value;
    if (dict_find(f, top, DICT_FD_SELECT, &value, 1) && value > 0)
        f->cff_at.fd_select = f->cff.offset + (u32)value;
    return true;
}

// CID-keyed fonts, the usual kind for Chinese, Japanese and Korean, are made of parts with
// subroutines of their own.
static u32 glyph_subrs(const Font *f, u32 glyph) {
    u32 select = f->cff_at.fd_select, part = 0;
    if (!f->cff_at.fd_array) return f->cff_at.local_subrs;
    if (!select) return local_subrs(f, index_item(f, f->cff_at.fd_array, 0));
    if (read8(f, select) == 0) {
        part = read8(f, select + 1 + glyph);
    } else {
        u32 low = 0,
            high = read16(
                f,
                select + 1); // ranges of glyphs; the last one that starts at or before this glyph
        while (low + 1 < high) {
            u32 middle = (low + high) / 2;
            if (read16(f, select + 3 + 3 * middle) <= glyph)
                low = middle;
            else
                high = middle;
        }
        part = read8(f, select + 5 + 3 * low);
    }
    return local_subrs(f, index_item(f, f->cff_at.fd_array, part));
}

// Operators of a glyph's program. "H" is level, "V" upright and "R" any direction.
enum {
    OP_HSTEM = 1,
    OP_VSTEM = 3,
    OP_VMOVE = 4,
    OP_RLINE = 5,
    OP_HLINE = 6,
    OP_VLINE = 7,
    OP_RCURVE = 8,
    OP_CALL_LOCAL = 10,
    OP_RETURN = 11,
    OP_ESCAPE = 12,
    OP_END = 14,
    OP_HSTEM_MASKED = 18,
    OP_HINT_MASK = 19,
    OP_COUNTER_MASK = 20,
    OP_RMOVE = 21,
    OP_HMOVE = 22,
    OP_VSTEM_MASKED = 23,
    OP_CURVES_LINE = 24,
    OP_LINES_CURVE = 25,
    OP_VVCURVE = 26,
    OP_HHCURVE = 27,
    OP_CALL_GLOBAL = 29,
    OP_VHCURVE = 30,
    OP_HVCURVE = 31,
};
enum { FLEX_LEVEL = 34, FLEX = 35, FLEX_LEVEL_ENDS = 36, FLEX_ONE_LINE = 37 }; // after OP_ESCAPE

typedef struct {
    const Font *font;
    Outline *out;
    u32 subrs;
    float stack[48], x, y;
    int depth, stems, budget; // budget: operators left before giving up
    bool done;
} CharString;

static void cff_line(CharString *c, float dx, float dy) {
    c->x += dx;
    c->y += dy;
    outline_line(c->out, c->x, c->y);
}
static void cff_move(CharString *c, float dx, float dy) {
    c->x += dx;
    c->y += dy;
    outline_move(c->out, c->x, c->y);
}
static void cff_curve(CharString *c, float dx1, float dy1, float dx2, float dy2, float dx3,
                      float dy3) {
    float x1 = c->x + dx1, y1 = c->y + dy1, x2 = x1 + dx2, y2 = y1 + dy2;
    c->x = x2 + dx3;
    c->y = y2 + dy3;
    add_segment(c->out, (Segment){SEGMENT_CUBIC, {x1, x2, c->x}, {y1, y2, c->y}});
}

// Curves that start and end level or upright by turns; the last one may end at an angle.
static void cff_alternating_curves(CharString *c, bool level) {
    const float *s = c->stack;
    int n = c->depth;
    for (int i = 0; i + 4 <= n; i += 4, level = !level) {
        float extra = n - i == 5 ? s[i + 4] : 0;
        if (level)
            cff_curve(c, s[i], 0, s[i + 1], s[i + 2], extra, s[i + 3]);
        else
            cff_curve(c, 0, s[i], s[i + 1], s[i + 2], s[i + 3], extra);
    }
}
static void cff_straight_lines(CharString *c, bool level) {
    for (int i = 0; i < c->depth; i++, level = !level)
        cff_line(c, level ? c->stack[i] : 0, level ? 0 : c->stack[i]);
}
// Curves that leave and arrive in the same direction, level or upright.
static void cff_same_way_curves(CharString *c, bool level) {
    const float *s = c->stack;
    int i = c->depth & 1;
    float extra = i ? s[0] : 0;
    for (; i + 4 <= c->depth; i += 4, extra = 0) {
        if (level)
            cff_curve(c, s[i], extra, s[i + 1], s[i + 2], s[i + 3], 0);
        else
            cff_curve(c, extra, s[i], s[i + 1], s[i + 2], 0, s[i + 3]);
    }
}
static void cff_lines_and_curves(CharString *c, int lines, int curves, bool lines_first) {
    const float *s = c->stack;
    for (int pass = 0; pass < 2; pass++) {
        if ((pass == 0) == lines_first)
            for (; lines && s + 2 <= c->stack + c->depth; lines--, s += 2)
                cff_line(c, s[0], s[1]);
        else
            for (; curves && s + 6 <= c->stack + c->depth; curves--, s += 6)
                cff_curve(c, s[0], s[1], s[2], s[3], s[4], s[5]);
    }
}
static void cff_flex(CharString *c, u32 op) {
    const float *s = c->stack; // missing operands read as 0: the stack is cleared before use
    switch (op) {
    case FLEX_LEVEL:
        cff_curve(c, s[0], 0, s[1], s[2], s[3], 0);
        cff_curve(c, s[4], 0, s[5], -s[2], s[6], 0);
        break;
    case FLEX:
        cff_curve(c, s[0], s[1], s[2], s[3], s[4], s[5]);
        cff_curve(c, s[6], s[7], s[8], s[9], s[10], s[11]);
        break;
    case FLEX_LEVEL_ENDS:
        cff_curve(c, s[0], s[1], s[2], s[3], s[4], 0);
        cff_curve(c, s[5], 0, s[6], s[7], s[8], -(s[1] + s[3] + s[7]));
        break;
    case FLEX_ONE_LINE: {
        float dx = s[0] + s[2] + s[4] + s[6] + s[8], dy = s[1] + s[3] + s[5] + s[7] + s[9];
        bool level = fabsf(dx) > fabsf(dy);
        cff_curve(c, s[0], s[1], s[2], s[3], s[4], s[5]);
        cff_curve(c, s[6], s[7], s[8], s[9], level ? s[10] : -dx, level ? -dy : s[10]);
        break;
    }
    default: break;
    }
}

static void cff_run(CharString *c, FontTable code, int depth);

static void cff_call(CharString *c, u32 index, int depth) {
    if (!c->depth) return;
    u32 count = index ? read16(c->font, index) : 0;
    int bias = count < 1240 ? 107 : count < 33900 ? 1131 : 32768;
    int number = (int)c->stack[--c->depth] + bias;
    if (number >= 0) cff_run(c, index_item(c->font, index, (u32)number), depth + 1);
}

static void cff_clear(CharString *c) {
    memset(c->stack, 0, sizeof c->stack);
    c->depth = 0;
}

static void cff_run(CharString *c, FontTable code, int depth) {
    if (depth > 10) return;
    const Font *f = c->font;
    float *s = c->stack;
    for (u64 at = code.offset, end = code.offset + (u64)code.length; at < end && !c->done;) {
        u32 b = read8(f, at++);
        if (b >= 32 || b == 28) { // a number
            float value;
            if (b == 255) {
                value = (float)(i32)read32(f, at) / 65536;
                at += 4;
            } else
                value = (float)cff_integer(f, b, &at);
            if (c->depth < (int)COUNT(c->stack)) s[c->depth++] = value;
            continue;
        }
        if (--c->budget < 0) {
            c->done = true;
            return;
        }
        switch (b) {
        case OP_CALL_LOCAL: cff_call(c, c->subrs, depth); continue;
        case OP_CALL_GLOBAL: cff_call(c, f->cff_at.global_subrs, depth); continue;
        case OP_RETURN: return;
        case OP_END: c->done = true; return;
        case OP_HSTEM:
        case OP_VSTEM:
        case OP_HSTEM_MASKED:
        case OP_VSTEM_MASKED: c->stems += c->depth / 2; break;
        case OP_HINT_MASK:
        case OP_COUNTER_MASK: // one bit per stem, some of which may still be on the stack
            c->stems += c->depth / 2;
            at += (u64)(c->stems + 7) / 8;
            break;
        // A glyph may put its width in front of the first move, so moves count from the end.
        case OP_VMOVE: cff_move(c, 0, c->depth ? s[c->depth - 1] : 0); break;
        case OP_HMOVE: cff_move(c, c->depth ? s[c->depth - 1] : 0, 0); break;
        case OP_RMOVE:
            if (c->depth >= 2) cff_move(c, s[c->depth - 2], s[c->depth - 1]);
            break;
        case OP_RLINE: cff_lines_and_curves(c, c->depth / 2, 0, true); break;
        case OP_HLINE: cff_straight_lines(c, true); break;
        case OP_VLINE: cff_straight_lines(c, false); break;
        case OP_RCURVE: cff_lines_and_curves(c, 0, c->depth / 6, false); break;
        case OP_CURVES_LINE: cff_lines_and_curves(c, 1, (c->depth - 2) / 6, false); break;
        case OP_LINES_CURVE: cff_lines_and_curves(c, (c->depth - 6) / 2, 1, true); break;
        case OP_VVCURVE: cff_same_way_curves(c, false); break;
        case OP_HHCURVE: cff_same_way_curves(c, true); break;
        case OP_VHCURVE: cff_alternating_curves(c, false); break;
        case OP_HVCURVE: cff_alternating_curves(c, true); break;
        case OP_ESCAPE: cff_flex(c, read8(f, at++)); break;
        default: break;
        }
        cff_clear(c);
    }
}

bool font_outline(const Font *f, u32 glyph, Arena *a, Outline *out) {
    *out = (Outline){.arena = a};
    if (f->cff.length) {
        CharString c = {.font = f, .out = out, .subrs = glyph_subrs(f, glyph), .budget = 20000};
        cff_run(&c, index_item(f, f->cff_at.glyphs, glyph), 0);
    } else {
        int budget = MAX_COMPONENTS;
        trace_glyph(f, glyph, out, 0, &budget);
    }
    return out->count > 1;
}

// ---- opening

bool font_file_name(const char *name) {
    return str_endsi(name, ".ttf") || str_endsi(name, ".otf") || str_endsi(name, ".ttc");
}

int font_collection_size(FontData data) {
    Font f = {.data = data};
    return read32(&f, 0) == TAG('t', 't', 'c', 'f') ? (int)MIN(read32(&f, 8), 64) : 1;
}

static void read_weight_axis(Font *f, FontTable fvar) {
    f->weight_axis = -1;
    f->axis_count = MIN((int)read16(f, fvar.offset + 8), MAX_AXES);
    u32 axes = fvar.offset + read16(f, fvar.offset + 4), size = read16(f, fvar.offset + 10);
    for (int i = 0; fvar.length && i < f->axis_count; i++) {
        u32 axis = axes + (u32)i * size;
        if (read32(f, axis) != TAG('w', 'g', 'h', 't')) continue;
        f->weight_axis = i;
        f->weight_min = read_i16(f, axis + 4);
        f->weight = read_i16(f, axis + 8); // the default instance
        f->weight_max = read_i16(f, axis + 12);
    }
}

// "avar" bends the scale of an axis: a list of pairs (from, to) between which positions are
// interpolated.
static float bend_axis(const Font *f, int axis, float position) {
    if (!f->avar.length) return position;
    u64 map = (u64)f->avar.offset + 8;
    for (int i = 0; i < axis; i++)
        map += 2 + 4 * (u64)read16(f, map);
    u32 count = read16(f, map);
    for (u32 i = 1; i < count; i++) {
        float from = read_f2dot14(f, map + 2 + 4 * i), to = read_f2dot14(f, map + 4 + 4 * i);
        float from0 = read_f2dot14(f, map + 4 * i - 2), to0 = read_f2dot14(f, map + 4 * i);
        if (position <= from && from > from0)
            return to0 + (to - to0) * (position - from0) / (from - from0);
    }
    return position;
}

void font_set_weight(Font *f, int weight) {
    if (f->weight_axis < 0 || !f->gvar.length) return;
    int base = f->weight;
    weight = CLAMP(weight, f->weight_min, MAX(f->weight_min, f->weight_max));
    int span = weight < base ? base - f->weight_min : f->weight_max - base;
    float position = span > 0 ? (float)(weight - base) / (float)span : 0;
    f->weight_position = bend_axis(f, f->weight_axis, CLAMP(position, -1, 1));
}

static int letter_height(const Font *f, u32 letter) {
    Arena scratch = {0};
    Outline o;
    int height = font_outline(f, font_glyph(f, letter), &scratch, &o) ? (int)outline_box(&o).y1 : 0;
    arena_release(&scratch);
    return height;
}

static void read_metrics(Font *f, u32 directory) {
    FontTable hhea = find_table(f, directory, TAG('h', 'h', 'e', 'a')),
              os2 = find_table(f, directory, TAG('O', 'S', '/', '2'));
    FontTable post = find_table(f, directory, TAG('p', 'o', 's', 't'));
    f->ascent = read_i16(f, hhea.offset + 4);
    f->descent = read_i16(f, hhea.offset + 6);
    f->metric_count = (int)read16(f, hhea.offset + 34);
    f->monospace = post.length && read32(f, post.offset + 12);
    if (!os2.length) {
        f->weight = 400;
    } else {
        u32 selection = read16(f, os2.offset + 62);
        const u32 use_typographic = 1 << 7;
        f->weight = (int)read16(f, os2.offset + 4);
        f->italic = selection & 1;
        if (selection & use_typographic || (!f->ascent && !f->descent)) {
            f->ascent = read_i16(f, os2.offset + 68);
            f->descent = read_i16(f, os2.offset + 70);
        }
        if (read16(f, os2.offset) >= 2 && os2.length >= 90) {
            f->x_height = read_i16(f, os2.offset + 86);
            f->cap_height = read_i16(f, os2.offset + 88);
        }
    }
    if (f->x_height <= 0) f->x_height = letter_height(f, 'x');
    if (f->cap_height <= 0) f->cap_height = letter_height(f, 'H');
}

bool font_open(Font *f, FontData data, int index, Err *err) {
    *f = (Font){.data = data, .weight_axis = -1};
    u32 directory = 0;
    if (index < 0 || index >= font_collection_size(data))
        return fail(err, "this font file has no font number %d", index);
    if (read32(f, 0) == TAG('t', 't', 'c', 'f')) directory = read32(f, 12 + 4 * (u64)index);
    u32 kind = read32(f, directory);
    if (kind != 0x00010000 && kind != TAG('O', 'T', 'T', 'O') && kind != TAG('t', 'r', 'u', 'e'))
        return fail(err, "not a font file");

    FontTable head = find_table(f, directory, TAG('h', 'e', 'a', 'd'));
    f->units_per_em = (int)read16(f, head.offset + 18);
    f->long_loca = read16(f, head.offset + 50) == 1;
    f->glyph_count = (int)read16(f, find_table(f, directory, TAG('m', 'a', 'x', 'p')).offset + 4);
    if (head.length < 54 || f->units_per_em < 16 || f->units_per_em > 16384)
        return fail(err, "the font has no usable header");

    FontTable cmap = find_table(f, directory, TAG('c', 'm', 'a', 'p'));
    if (cmap.length) choose_cmap(f, cmap);
    if (!f->cmap_format) return fail(err, "the font has no Unicode character map");

    f->hmtx = find_table(f, directory, TAG('h', 'm', 't', 'x'));
    f->glyf = find_table(f, directory, TAG('g', 'l', 'y', 'f'));
    f->loca = find_table(f, directory, TAG('l', 'o', 'c', 'a'));
    f->cff = find_table(f, directory, TAG('C', 'F', 'F', ' '));
    bool has_outlines = f->cff.length ? cff_open(f) : f->glyf.length && f->loca.length;
    if (!has_outlines) return fail(err, "the font has no outlines that can be read");

    FontTable gpos = find_table(f, directory, TAG('G', 'P', 'O', 'S')),
              kern = find_table(f, directory, TAG('k', 'e', 'r', 'n'));
    if (gpos.length) find_gpos_kerning(f, gpos);
    if (!f->gpos_lookup_count && kern.length) find_old_kerning(f, kern);

    read_metrics(f, directory);
    FontTable fvar = find_table(f, directory, TAG('f', 'v', 'a', 'r'));
    if (fvar.length) {
        f->gvar = find_table(f, directory, TAG('g', 'v', 'a', 'r'));
        f->avar = find_table(f, directory, TAG('a', 'v', 'a', 'r'));
        read_weight_axis(f, fvar);
    }
    return true;
}
