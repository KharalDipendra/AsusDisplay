// Opens a font: its tables, metrics, characters and widths.
#include "font.h"
#include "cff.h"
#include "glyf.h"
#include "kerning.h"
#include "sfnt.h"
#include "variations.h"
#include "base/text.h"
#include <math.h>

// `directory`: where the font's list of tables begins.
static FontTable find_table(const Font *f, u32 directory, u32 tag) {
    enum { HEADER_SIZE = 12, RECORD_SIZE = 16 };
    u32 count = read_u16(f, directory + 4);
    for (u32 i = 0; i < count; i++) {
        u64 record = (u64)directory + HEADER_SIZE + RECORD_SIZE * i;
        if (read_u32(f, record) != tag) continue;
        u32 offset = read_u32(f, record + 8), length = read_u32(f, record + 12);
        if (offset >= f->data.len) break;
        return (FontTable){offset, (u32)MIN(length, f->data.len - offset)};
    }
    return (FontTable){0};
}

// ---- characters

// Formats: the first 65536 characters, and all.
enum { CMAP_SEGMENTS = 4, CMAP_GROUPS = 12 };

// Takes the Unicode map with the higher format.
static void choose_cmap(Font *f, FontTable cmap) {
    enum { PLATFORM_UNICODE = 0, PLATFORM_WINDOWS = 3, WINDOWS_BMP = 1, WINDOWS_FULL = 10 };
    u32 count = MIN(read_u16(f, cmap.offset + 2), 64);
    for (u32 i = 0; i < count; i++) {
        u32 record = cmap.offset + 4 + 8 * i;
        u32 platform = read_u16(f, record), encoding = read_u16(f, record + 2);
        u32 subtable = cmap.offset + read_u32(f, record + 4);
        int format = (int)read_u16(f, subtable);
        bool unicode = platform == PLATFORM_UNICODE
                       || (platform == PLATFORM_WINDOWS
                           && (encoding == WINDOWS_BMP || encoding == WINDOWS_FULL));
        bool readable = format == CMAP_SEGMENTS || format == CMAP_GROUPS;
        if (!unicode || !readable || format <= f->cmap.format) continue;
        f->cmap.subtable = subtable;
        f->cmap.format = format;
    }
}

// Four lists with a number for each segment: end, start, delta and range offset.
static u32 find_in_segments(const Font *f, u32 codepoint) {
    if (codepoint > 0xffff) return 0;
    u32 list_size = read_u16(f, f->cmap.subtable + 6) & ~1u, count = list_size / 2;
    u64 ends = (u64)f->cmap.subtable + 14, starts = ends + list_size + 2;
    u64 deltas = starts + list_size, range_offsets = deltas + list_size;
    u32 low = 0, high = count;
    while (low < high) {
        u32 middle = (low + high) / 2;
        if (read_u16(f, ends + 2 * middle) < codepoint)
            low = middle + 1;
        else
            high = middle;
    }
    u32 segment = 2 * low, start = read_u16(f, starts + segment);
    if (low >= count || codepoint < start) return 0;
    u32 delta = read_u16(f, deltas + segment), range_offset = read_u16(f, range_offsets + segment);
    if (!range_offset) return (codepoint + delta) & 0xffff;
    // It counts from its own place in the file.
    u32 glyph = read_u16(f, range_offsets + segment + range_offset + 2 * (codepoint - start));
    return glyph ? (glyph + delta) & 0xffff : 0;
}

// Groups of characters in a row whose glyphs are in a row too.
static u32 find_in_groups(const Font *f, u32 codepoint) {
    u32 low = 0, high = MIN(read_u32(f, f->cmap.subtable + 12), 0x110000);
    while (low < high) {
        u32 middle = (low + high) / 2;
        u64 group = (u64)f->cmap.subtable + 16 + 12 * (u64)middle;
        u32 first = read_u32(f, group), last = read_u32(f, group + 4);
        if (codepoint < first)
            high = middle;
        else if (codepoint > last)
            low = middle + 1;
        else
            return read_u32(f, group + 8) + (codepoint - first);
    }
    return 0;
}

u32 font_glyph(const Font *f, u32 codepoint) {
    u32 glyph = 0;
    if (f->cmap.format == CMAP_GROUPS)
        glyph = find_in_groups(f, codepoint);
    else if (f->cmap.format == CMAP_SEGMENTS)
        glyph = find_in_segments(f, codepoint);
    return glyph < (u32)f->glyph_count ? glyph : 0;
}

// ---- outlines and widths

bool font_outline(const Font *f, u32 glyph, Arena *a, Outline *out) {
    *out = (Outline){.arena = a};
    return f->cff.table.length ? cff_outline(f, glyph, out) : glyf_outline(f, glyph, out);
}

// Glyphs beyond the end of the list are as wide as the last one.
static float default_advance(const Font *f, u32 glyph) {
    if (!f->metric_count) return 0;
    u32 last = (u32)f->metric_count - 1;
    return (float)read_u16(f, f->hmtx.offset + 4 * (u64)MIN(glyph, last));
}

// Variations move the width with the outline.
static float varied_advance(const Font *f, u32 glyph) {
    Arena scratch = {0};
    GlyphPoints points = glyf_movable_points(f, glyph, &scratch);
    apply_variations(f, glyph, points, false, &scratch);
    const GlyphPoint *phantom = points.at + points.count;
    float advance = default_advance(f, glyph);
    advance += phantom[PHANTOM_RIGHT].x - phantom[PHANTOM_LEFT].x;
    arena_release(&scratch);
    return MAX(roundf(advance), 0);
}

float font_advance(const Font *f, u32 glyph) {
    bool varies = f->gvar.length && f->weight_position != 0;
    return varies ? varied_advance(f, glyph) : default_advance(f, glyph);
}

// ---- metrics

static int letter_height(const Font *f, u32 letter) {
    Arena scratch = {0};
    Outline outline;
    int height = 0;
    if (font_outline(f, font_glyph(f, letter), &scratch, &outline))
        height = (int)outline_box(&outline).top;
    arena_release(&scratch);
    return height;
}

static void read_os2(Font *f, FontTable os2) {
    enum { ITALIC = 1 << 0, USE_TYPO_METRICS = 1 << 7 };
    u32 version = read_u16(f, os2.offset), selection = read_u16(f, os2.offset + 62);
    f->italic = selection & ITALIC;
    if (selection & USE_TYPO_METRICS || (!f->ascent && !f->descent)) {
        f->ascent = read_i16(f, os2.offset + 68);
        f->descent = read_i16(f, os2.offset + 70);
    }
    if (version >= 2 && os2.length >= 90) {
        f->x_height = read_i16(f, os2.offset + 86);
        f->cap_height = read_i16(f, os2.offset + 88);
    }
}

static void read_metrics(Font *f, u32 directory) {
    FontTable hhea = find_table(f, directory, TAG('h', 'h', 'e', 'a'));
    f->ascent = read_i16(f, hhea.offset + 4);
    f->descent = read_i16(f, hhea.offset + 6);
    f->metric_count = (int)read_u16(f, hhea.offset + 34);
    FontTable post = find_table(f, directory, TAG('p', 'o', 's', 't'));
    f->monospace = post.length && read_u32(f, post.offset + 12);
    FontTable os2 = find_table(f, directory, TAG('O', 'S', '/', '2'));
    if (os2.length) read_os2(f, os2);
    if (f->x_height <= 0) f->x_height = letter_height(f, 'x');
    if (f->cap_height <= 0) f->cap_height = letter_height(f, 'H');
}

// ---- opening

bool font_has_file_name(const char *name) {
    return str_endsi(name, ".ttf") || str_endsi(name, ".otf") || str_endsi(name, ".ttc");
}

static bool is_collection(const Font *f) {
    return read_u32(f, 0) == TAG('t', 't', 'c', 'f');
}

int font_collection_size(FontData data) {
    Font f = {.data = data};
    return is_collection(&f) ? (int)MIN(read_u32(&f, 8), 64) : 1;
}

static bool read_header(Font *f, u32 directory, Err *err) {
    const u32 true_type = 0x00010000;
    u32 kind = read_u32(f, directory);
    if (kind != true_type && kind != TAG('O', 'T', 'T', 'O') && kind != TAG('t', 'r', 'u', 'e'))
        return fail(err, "not a font file");
    FontTable head = find_table(f, directory, TAG('h', 'e', 'a', 'd'));
    FontTable maxp = find_table(f, directory, TAG('m', 'a', 'x', 'p'));
    f->units_per_em = (int)read_u16(f, head.offset + 18);
    f->glyf.long_loca = read_u16(f, head.offset + 50) == 1;
    f->glyph_count = (int)read_u16(f, maxp.offset + 4);
    if (head.length < 54 || f->units_per_em < 16 || f->units_per_em > 16384)
        return fail(err, "the font has no usable header");
    return true;
}

static bool find_outlines(Font *f, u32 directory) {
    f->glyf.table = find_table(f, directory, TAG('g', 'l', 'y', 'f'));
    f->glyf.loca = find_table(f, directory, TAG('l', 'o', 'c', 'a'));
    f->cff.table = find_table(f, directory, TAG('C', 'F', 'F', ' '));
    if (f->cff.table.length) return cff_open(f);
    return f->glyf.table.length && f->glyf.loca.length;
}

bool font_open(Font *f, FontData data, int number, Err *err) {
    *f = (Font){.data = data, .weight_axis = -1};
    if (number < 0 || number >= font_collection_size(data))
        return fail(err, "this font file has no font number %d", number);
    u32 directory = is_collection(f) ? read_u32(f, 12 + 4 * (u64)number) : 0;
    if (!read_header(f, directory, err)) return false;

    FontTable cmap = find_table(f, directory, TAG('c', 'm', 'a', 'p'));
    if (cmap.length) choose_cmap(f, cmap);
    if (!f->cmap.format) return fail(err, "the font has no Unicode character map");
    if (!find_outlines(f, directory)) return fail(err, "the font has no outlines that can be read");

    f->hmtx = find_table(f, directory, TAG('h', 'm', 't', 'x'));
    kerning_open(f, find_table(f, directory, TAG('G', 'P', 'O', 'S')),
                 find_table(f, directory, TAG('k', 'e', 'r', 'n')));
    read_metrics(f, directory);

    FontTable fvar = find_table(f, directory, TAG('f', 'v', 'a', 'r'));
    if (fvar.length) {
        f->gvar = find_table(f, directory, TAG('g', 'v', 'a', 'r'));
        f->avar = find_table(f, directory, TAG('a', 'v', 'a', 'r'));
        variations_open(f, fvar);
    }
    return true;
}
