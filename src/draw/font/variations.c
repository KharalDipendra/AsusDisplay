#include "variations.h"
#include "sfnt.h"
#include <string.h>

#define MAX_AXES 16
#define MAX_TUPLES 512 // far more than real fonts have

// ---- the weight axis

// A number with 16 binary places, of which only the whole part matters for a weight.
static int read_fixed(const Font *f, u32 at) {
    return read_i16(f, at);
}

void variations_open(Font *f, FontTable fvar) {
    f->weight_axis = -1;
    f->axis_count = MIN((int)read_u16(f, fvar.offset + 8), MAX_AXES);
    u32 axes = fvar.offset + read_u16(f, fvar.offset + 4);
    u32 record_size = read_u16(f, fvar.offset + 10);
    for (int i = 0; i < f->axis_count; i++) {
        u32 axis = axes + (u32)i * record_size;
        if (read_u32(f, axis) != TAG('w', 'g', 'h', 't')) continue;
        f->weight_axis = i;
        f->weight_min = read_fixed(f, axis + 4);
        f->weight_default = read_fixed(f, axis + 8);
        f->weight_max = read_fixed(f, axis + 12);
    }
}

// The table "avar" bends the scale of an axis: a list of pairs (from, to), between which positions
// are interpolated.
static float bend_axis(const Font *f, int axis, float position) {
    if (!f->avar.length) return position;
    u64 map = (u64)f->avar.offset + 8;
    for (int i = 0; i < axis; i++)
        map += 2 + 4 * (u64)read_u16(f, map);
    u32 count = read_u16(f, map);
    for (u32 i = 1; i < count; i++) {
        u64 pair = map + 2 + 4 * i;
        float last_from = read_f2dot14(f, pair - 4), last_to = read_f2dot14(f, pair - 2);
        float from = read_f2dot14(f, pair), to = read_f2dot14(f, pair + 2);
        if (position > from || from <= last_from) continue;
        return last_to + (to - last_to) * (position - last_from) / (from - last_from);
    }
    return position;
}

void font_set_weight(Font *f, int weight) {
    if (f->weight_axis < 0 || !f->gvar.length) return;
    weight = CLAMP(weight, f->weight_min, MAX(f->weight_min, f->weight_max));
    int away = weight - f->weight_default;
    int span = away < 0 ? f->weight_default - f->weight_min : f->weight_max - f->weight_default;
    float position = span > 0 ? CLAMP((float)away / (float)span, -1, 1) : 0;
    f->weight_position = bend_axis(f, f->weight_axis, position);
}

// ---- the tuples of a glyph

// The variations of a glyph are a list of "tuples". Each has a place on the axes where it applies
// fully (its peak), a region around that place where it fades out, and a delta for some or all of
// the points.
enum { SHARED_POINT_NUMBERS = 0x8000, TUPLE_COUNT_MASK = 0x0fff };
enum {
    EMBEDDED_PEAK_TUPLE = 0x8000,
    INTERMEDIATE_REGION = 0x4000,
    PRIVATE_POINT_NUMBERS = 0x2000,
    TUPLE_INDEX_MASK = 0x0fff
};

// Where the glyph's variations are. 0: it looks the same at every weight.
static u32 find_variation_data(const Font *f, u32 glyph) {
    u32 gvar = f->gvar.offset, offsets = gvar + 20;
    if (!f->gvar.length || glyph >= read_u16(f, gvar + 12)) return 0;
    bool long_offsets = read_u16(f, gvar + 14) & 1;
    u32 start, end;
    if (long_offsets) {
        start = read_u32(f, offsets + 4 * glyph);
        end = read_u32(f, offsets + 4 * glyph + 4);
    } else {
        start = 2 * read_u16(f, offsets + 2 * glyph);
        end = 2 * read_u16(f, offsets + 2 * glyph + 2);
    }
    return end > start ? gvar + read_u32(f, gvar + 16) + start : 0;
}

typedef struct {
    u32 data_size;
    // Offset of a number for each axis.
    u32 peak;
    // Offset of a start for each axis and then an end for each; 0: from 0 to the peak.
    u32 region;
    bool private_points;
} TupleHeader;

// Moves `at` past the header.
static TupleHeader read_tuple_header(const Font *f, u32 *at) {
    u32 tuple_size = 2 * (u32)f->axis_count, index = read_u16(f, *at + 2);
    TupleHeader header = {.data_size = read_u16(f, *at),
                          .private_points = index & PRIVATE_POINT_NUMBERS};
    *at += 4;
    if (index & EMBEDDED_PEAK_TUPLE) {
        header.peak = *at;
        *at += tuple_size;
    } else {
        u32 shared_tuples = f->gvar.offset + read_u32(f, f->gvar.offset + 8);
        header.peak = shared_tuples + (index & TUPLE_INDEX_MASK) * tuple_size;
    }
    if (index & INTERMEDIATE_REGION) {
        header.region = *at;
        *at += 2 * tuple_size;
    }
    return header;
}

// How much of a tuple applies at the weight in use, 0 to 1. All other axes stay at their default.
static float tuple_scalar(const Font *f, const TupleHeader *header) {
    float scalar = 1;
    for (int axis = 0; axis < f->axis_count; axis++) {
        float peak = read_f2dot14(f, header->peak + 2 * (u32)axis);
        float position = axis == f->weight_axis ? f->weight_position : 0;
        if (peak == 0 || position == peak) continue;
        float start = MIN(peak, 0), end = MAX(peak, 0);
        if (header->region) {
            start = read_f2dot14(f, header->region + 2 * (u32)axis);
            end = read_f2dot14(f, header->region + 2 * (u32)(f->axis_count + axis));
        }
        if (position <= start || position >= end) return 0;
        if (position < peak)
            scalar *= (position - start) / (peak - start);
        else
            scalar *= (end - position) / (end - peak);
    }
    return scalar;
}

// ---- which points a tuple moves

typedef struct {
    u16 *at;
    int count;
} PointNumbers;

static void list_all_points(PointNumbers *numbers, int point_count) {
    for (int i = 0; i < point_count; i++)
        numbers->at[i] = (u16)i;
    numbers->count = point_count;
}

// In runs: how many numbers follow, and whether each is a byte or a word. They are distances from
// the number before. A total of 0 stands for all points.
static u64 read_point_numbers(const Font *f, u64 at, PointNumbers *numbers, int point_count) {
    enum { WORDS = 0x80, RUN_LENGTH = 0x7f };
    int total = (int)read_u8(f, at++);
    if (total & WORDS) total = (total & RUN_LENGTH) << 8 | (int)read_u8(f, at++);
    if (!total) {
        list_all_points(numbers, point_count);
        return at;
    }
    numbers->count = MIN(total, point_count);
    for (int n = 0, number = 0; n < numbers->count;) {
        u32 control = read_u8(f, at++);
        for (u32 run = 0; run <= (control & RUN_LENGTH) && n < numbers->count; run++) {
            number += (int)(control & WORDS ? read_u16(f, at) : read_u8(f, at));
            at += control & WORDS ? 2 : 1;
            numbers->at[n++] = (u16)number;
        }
    }
    return at;
}

// ---- how far it moves them

typedef struct {
    float x, y;
    // The font says it; otherwise it follows from its neighbours.
    bool known;
} Delta;
typedef enum { AXIS_X, AXIS_Y } DeltaAxis;

// One direction of the deltas, in the order of `numbers` and in runs as well: zeros, bytes or
// words.
static u64 read_deltas(const Font *f, u64 at, PointNumbers numbers, DeltaAxis axis, Delta *deltas,
                       int point_count) {
    enum { ZEROS = 0x80, WORDS = 0x40, RUN_LENGTH = 0x3f };
    for (int n = 0; n < numbers.count;) {
        u32 control = read_u8(f, at++);
        for (u32 run = 0; run <= (control & RUN_LENGTH) && n < numbers.count; run++, n++) {
            int value = 0;
            if (!(control & ZEROS)) {
                value = control & WORDS ? read_i16(f, at) : read_i8(f, at);
                at += control & WORDS ? 2 : 1;
            }
            if (numbers.at[n] >= point_count) continue;
            Delta *delta = &deltas[numbers.at[n]];
            if (axis == AXIS_X)
                delta->x = (float)value;
            else
                delta->y = (float)value;
            delta->known = true;
        }
    }
    return at;
}

// A place that a neighbouring point was at, and how far it moved.
typedef struct {
    float place, delta;
} Neighbour;

// Between the neighbours in proportion, and beyond them like the nearer one.
static float follow(float place, Neighbour a, Neighbour b) {
    if (a.place == b.place) return a.delta == b.delta ? a.delta : 0;
    Neighbour low = a.place < b.place ? a : b, high = a.place < b.place ? b : a;
    if (place <= low.place) return low.delta;
    if (place >= high.place) return high.delta;
    return low.delta + (high.delta - low.delta) * (place - low.place) / (high.place - low.place);
}

// Points of a contour that the tuple leaves out follow the nearest ones before and after them that
// it does move.
static void infer_deltas(const GlyphPoint *p, Delta *deltas, int count) {
    int first = 0;
    while (first < count && !deltas[first].known)
        first++;
    if (first == count) return;
    int before = first;
    for (int step = 1; step <= count; step++) {
        int after = (first + step) % count;
        const Delta *a = &deltas[before], *b = &deltas[after];
        if (!b->known) continue;
        for (int i = (before + 1) % count; i != after; i = (i + 1) % count) {
            deltas[i].x = follow(p[i].x, (Neighbour){p[before].x, a->x},
                                 (Neighbour){p[after].x, b->x});
            deltas[i].y = follow(p[i].y, (Neighbour){p[before].y, a->y},
                                 (Neighbour){p[after].y, b->y});
        }
        before = after;
    }
}

static void infer_contour_deltas(GlyphPoints points, Delta *deltas) {
    for (int first = 0, i = 0; i < points.count; i++) {
        if (!points.at[i].ends_contour) continue;
        infer_deltas(points.at + first, deltas + first, i + 1 - first);
        first = i + 1;
    }
}

// ---- all of it

void apply_variations(const Font *f, u32 glyph, GlyphPoints points, bool contours, Arena *a) {
    u32 record = f->weight_position == 0 ? 0 : find_variation_data(f, glyph);
    if (!record) return;
    int all = points.count + PHANTOM_COUNT;
    PointNumbers shared_numbers = {NEW_ARRAY(a, u16, all), 0};
    PointNumbers private_numbers = {NEW_ARRAY(a, u16, all), 0};
    Delta *deltas = NEW_ARRAY(a, Delta, all), *total = NEW_ARRAY(a, Delta, all);

    u32 tuples = read_u16(f, record), header_at = record + 4;
    u64 data = (u64)record + read_u16(f, record + 2);
    if (tuples & SHARED_POINT_NUMBERS)
        data = read_point_numbers(f, data, &shared_numbers, all);
    else
        list_all_points(&shared_numbers, all);

    for (u32 i = 0; i < MIN(tuples & TUPLE_COUNT_MASK, MAX_TUPLES); i++) {
        TupleHeader header = read_tuple_header(f, &header_at);
        u64 at = data;
        data += header.data_size;
        float scalar = tuple_scalar(f, &header);
        if (scalar == 0) continue;
        PointNumbers numbers = shared_numbers;
        if (header.private_points) {
            at = read_point_numbers(f, at, &private_numbers, all);
            numbers = private_numbers;
        }
        memset(deltas, 0, sizeof(Delta) * (size_t)all);
        at = read_deltas(f, at, numbers, AXIS_X, deltas, all);
        read_deltas(f, at, numbers, AXIS_Y, deltas, all);
        for (int p = 0; p < all; p++) {
            deltas[p].x *= scalar;
            deltas[p].y *= scalar;
        }
        if (contours) infer_contour_deltas(points, deltas);
        for (int p = 0; p < all; p++) {
            total[p].x += deltas[p].x;
            total[p].y += deltas[p].y;
        }
    }
    for (int p = 0; p < all; p++) {
        points.at[p].x += total[p].x;
        points.at[p].y += total[p].y;
    }
}
