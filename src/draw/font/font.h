// Reads one TrueType or OpenType font: characters, widths, kerning and outlines. The names are
// those of the OpenType specification.
//
// Font files may be damaged. Every read is checked against the file's length and gives 0 outside of
// it (see sfnt.h), and all loops are bounded.
#pragma once
#include "base/arena.h"
#include "base/error.h"
#include "outline.h"

typedef struct {
    const u8 *ptr;
    size_t len;
} FontData;

// A stretch of the file. A length of 0 means that the font has no such table.
typedef struct {
    u32 offset, length;
} FontTable;

typedef struct {
    // The whole file, which may be a collection.
    FontData data;
    int glyph_count, units_per_em;

    // Vertical metrics in font units. The descent is negative.
    int ascent, descent, x_height, cap_height;
    bool italic, monospace;

    // Widths.
    FontTable hmtx;
    int metric_count;

    struct {
        // Offset of the character map in use.
        u32 subtable;
        // 4 or 12.
        int format;
    } cmap;

    struct {
        // Offsets of the kerning lookups of the table "GPOS".
        u32 lookups[8];
        int lookup_count;
        // The old table "kern", when there is no other.
        u32 pairs, pair_count;
    } kerning;

    // TrueType outlines ...
    struct {
        FontTable table, loca;
        bool long_loca;
    } glyf;
    // ... or CFF outlines. Offsets of what is inside; 0 means that it is not there.
    struct {
        FontTable table;
        u32 char_strings, global_subrs, local_subrs, fd_array, fd_select;
    } cff;

    // Variable fonts.
    FontTable gvar, avar;
    int axis_count;
    // Number of the axis "wght", or -1.
    int weight_axis;
    int weight_min, weight_default, weight_max;
    // Of the weight in use, on the scale of the axis from -1 to 1.
    float weight_position;
} Font;

// Picks font `number` out of a collection; a plain font is number 0. The Font keeps pointing into
// `data`.
bool font_open(Font *f, FontData data, int number, Err *err);
// 1 for a plain font.
int font_collection_size(FontData data);
// Whether a file of this name can be a font.
bool font_has_file_name(const char *name);
// 100 to 900, for variable fonts only.
void font_set_weight(Font *f, int weight);

// Everything below is in font units.
// 0: not in this font.
u32 font_glyph(const Font *f, u32 codepoint);
float font_advance(const Font *f, u32 glyph);
float font_kerning(const Font *f, u32 left, u32 right);
// False: nothing to draw.
bool font_outline(const Font *f, u32 glyph, Arena *a, Outline *out);
