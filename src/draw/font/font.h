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
    FontData data; // the whole file, which may be a collection
    int glyph_count, units_per_em;

    // Vertical metrics in font units. The descent is negative.
    int ascent, descent, x_height, cap_height;
    bool italic, monospace;

    FontTable hmtx; // widths
    int metric_count;

    struct {
        u32 subtable; // offset of the character map in use
        int format;   // 4 or 12
    } cmap;

    struct {
        u32 lookups[8]; // offsets of the kerning lookups of the table "GPOS"
        int lookup_count;
        u32 pairs, pair_count; // the old table "kern", when there is no other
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
    int weight_axis; // number of the axis "wght", or -1
    int weight_min, weight_default, weight_max;
    float weight_position; // of the weight in use, on the scale of the axis from -1 to 1
} Font;

// Picks font `number` out of a collection; a plain font is number 0. The Font keeps pointing into
// `data`.
bool font_open(Font *f, FontData data, int number, Err *err);
int font_collection_size(FontData data);   // 1 for a plain font
bool font_has_file_name(const char *name); // whether a file of this name can be a font
void font_set_weight(Font *f, int weight); // 100 to 900, for variable fonts only

// Everything below is in font units.
u32 font_glyph(const Font *f, u32 codepoint); // 0: not in this font
float font_advance(const Font *f, u32 glyph);
float font_kerning(const Font *f, u32 left, u32 right);
bool font_outline(const Font *f, u32 glyph, Arena *a, Outline *out); // false: nothing to draw
