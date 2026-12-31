#include "kerning.h"
#include "sfnt.h"
#include "base/types.h"

// ---- groups of glyphs

// The position of a glyph in a Coverage table, or -1.
static int coverage_index(const Font *f, u32 table, u32 glyph) {
    bool is_list = read_u16(f, table) == 1; // of glyphs; otherwise a list of ranges
    u32 low = 0, high = read_u16(f, table + 2), record_size = is_list ? 2 : 6;
    while (low < high) {
        u32 middle = (low + high) / 2, record = table + 4 + record_size * middle;
        u32 first = read_u16(f, record), last = is_list ? first : read_u16(f, record + 2);
        if (glyph < first)
            high = middle;
        else if (glyph > last)
            low = middle + 1;
        else
            return (int)(is_list ? middle : read_u16(f, record + 4) + glyph - first);
    }
    return -1;
}

// What a ClassDef table says about a glyph; 0 when it says nothing.
static u32 glyph_class(const Font *f, u32 table, u32 glyph) {
    if (read_u16(f, table) == 1) { // one class for each glyph of a range
        u32 first = read_u16(f, table + 2), count = read_u16(f, table + 4);
        if (glyph < first || glyph - first >= count) return 0;
        return read_u16(f, table + 6 + 2 * (glyph - first));
    }
    u32 low = 0, high = read_u16(f, table + 2);
    while (low < high) {
        u32 middle = (low + high) / 2, record = table + 4 + 6 * middle;
        if (glyph < read_u16(f, record))
            high = middle;
        else if (glyph > read_u16(f, record + 2))
            low = middle + 1;
        else
            return read_u16(f, record + 4);
    }
    return 0;
}

// ---- GPOS

// A ValueRecord holds one number for each bit that is set in its format, lowest bit first.
enum { VALUE_X_PLACEMENT = 1, VALUE_Y_PLACEMENT = 2, VALUE_X_ADVANCE = 4 };

static u32 value_size(u32 format) {
    return 2 * (u32)__builtin_popcount(format);
}

static int read_x_advance(const Font *f, u32 value, u32 format) {
    if (!(format & VALUE_X_ADVANCE)) return 0;
    return read_i16(f, value + value_size(format & (VALUE_X_PLACEMENT | VALUE_Y_PLACEMENT)));
}

// A PairPos subtable of format 1 lists the second glyphs of each first one. Returns whether the
// pair is there.
static bool find_listed_pair(const Font *f, u32 table, u32 covered, u32 right, int *advance) {
    u32 format1 = read_u16(f, table + 4), format2 = read_u16(f, table + 6);
    if (covered >= read_u16(f, table + 8)) return false;
    u32 pair_set = table + read_u16(f, table + 10 + 2 * covered);
    u32 record_size = 2 + value_size(format1) + value_size(format2);
    u32 low = 0, high = read_u16(f, pair_set);
    while (low < high) {
        u32 middle = (low + high) / 2, record = pair_set + 2 + middle * record_size;
        u32 second_glyph = read_u16(f, record);
        if (second_glyph == right) {
            *advance = read_x_advance(f, record + 2, format1);
            return true;
        }
        if (right < second_glyph)
            high = middle;
        else
            low = middle + 1;
    }
    return false;
}

// Format 2 has a table with a row for each class of the left glyph and a column for each class of
// the right one.
static void find_class_pair(const Font *f, u32 table, u32 left, u32 right, int *advance) {
    u32 format1 = read_u16(f, table + 4), format2 = read_u16(f, table + 6);
    u32 class1 = glyph_class(f, table + read_u16(f, table + 8), left);
    u32 class2 = glyph_class(f, table + read_u16(f, table + 10), right);
    u32 class1_count = read_u16(f, table + 12), class2_count = read_u16(f, table + 14);
    if (class1 >= class1_count || class2 >= class2_count) return;
    u32 record_size = value_size(format1) + value_size(format2);
    u32 record = table + 16 + (class1 * class2_count + class2) * record_size;
    *advance = read_x_advance(f, record, format1);
}

// Returns whether the subtable settles the matter, so that the ones after it do not count.
static bool pair_adjustment(const Font *f, u32 table, u32 left, u32 right, int *advance) {
    int covered = coverage_index(f, table + read_u16(f, table + 2), left);
    if (covered < 0) return false;
    if (read_u16(f, table) != 2) return find_listed_pair(f, table, (u32)covered, right, advance);
    find_class_pair(f, table, left, right, advance);
    return true;
}

enum { LOOKUP_PAIR_ADJUSTMENT = 2, LOOKUP_EXTENSION = 9 };

static int lookup_kerning(const Font *f, u32 lookup, u32 left, u32 right) {
    u32 lookup_type = read_u16(f, lookup), count = read_u16(f, lookup + 4);
    int advance = 0;
    for (u32 i = 0; i < count; i++) {
        u32 table = lookup + read_u16(f, lookup + 6 + 2 * i), type = lookup_type;
        if (type == LOOKUP_EXTENSION) { // says where the real subtable is
            type = read_u16(f, table + 2);
            table += read_u32(f, table + 4);
        }
        if (type != LOOKUP_PAIR_ADJUSTMENT) continue;
        if (pair_adjustment(f, table, left, right, &advance)) break;
    }
    return advance;
}

static void add_lookup(Font *f, u32 lookup) {
    int count = f->kerning.lookup_count;
    for (int i = 0; i < count; i++)
        if (f->kerning.lookups[i] == lookup) return; // it serves several languages
    if (count == (int)COUNT(f->kerning.lookups)) return;
    f->kerning.lookups[f->kerning.lookup_count++] = lookup;
}

static void find_gpos_lookups(Font *f, u32 gpos) {
    u32 feature_list = gpos + read_u16(f, gpos + 6), lookup_list = gpos + read_u16(f, gpos + 8);
    u32 feature_count = read_u16(f, feature_list);
    for (u32 i = 0; i < feature_count; i++) {
        u32 record = feature_list + 2 + 6 * i;
        if (read_u32(f, record) != TAG('k', 'e', 'r', 'n')) continue;
        u32 feature = feature_list + read_u16(f, record + 4);
        u32 lookup_count = MIN(read_u16(f, feature + 2), COUNT(f->kerning.lookups));
        for (u32 j = 0; j < lookup_count; j++) {
            u32 number = read_u16(f, feature + 4 + 2 * j);
            add_lookup(f, lookup_list + read_u16(f, lookup_list + 2 + 2 * number));
        }
    }
}

// ---- kern

// Only the usual kind: a single sorted list of pairs.
static void find_kern_pairs(Font *f, FontTable kern) {
    u32 subtable = kern.offset + 4, format = read_u16(f, subtable + 4) >> 8;
    if (kern.length < 18 || read_u16(f, kern.offset) != 0 || format != 0) return;
    f->kerning.pair_count = read_u16(f, subtable + 6);
    f->kerning.pairs = subtable + 14;
}

static int kern_pair(const Font *f, u32 left, u32 right) {
    u32 low = 0, high = f->kerning.pair_count, wanted = left << 16 | right;
    while (low < high) {
        u32 middle = (low + high) / 2, record = f->kerning.pairs + 6 * middle;
        u32 pair = read_u32(f, record);
        if (pair == wanted) return read_i16(f, record + 4);
        if (wanted < pair)
            high = middle;
        else
            low = middle + 1;
    }
    return 0;
}

// ---- both

void kerning_open(Font *f, FontTable gpos, FontTable kern) {
    if (gpos.length) find_gpos_lookups(f, gpos.offset);
    if (!f->kerning.lookup_count && kern.length) find_kern_pairs(f, kern);
}

float font_kerning(const Font *f, u32 left, u32 right) {
    if (!f->kerning.lookup_count) return (float)kern_pair(f, left, right);
    int total = 0;
    for (int i = 0; i < f->kerning.lookup_count; i++)
        total += lookup_kerning(f, f->kerning.lookups[i], left, right);
    return (float)total;
}
