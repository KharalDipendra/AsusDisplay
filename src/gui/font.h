// Reads one TrueType or OpenType font: outlines (glyf with its variations, and CFF), character map, widths and kerning.
// Font files may be damaged. Every read is checked against the file's length and gives 0 outside, and all loops are bounded.
#pragma once
#include "../base/base.h"

typedef struct { const u8 *ptr; size_t len; } FontData;
typedef struct { u32 offset, length; } FontTable;           // length 0: the font has no such table

typedef struct {
    FontData data;                                          // the whole file, which may be a collection
    FontTable glyf, loca, hmtx, gvar, avar, cff;
    u32 cmap;                                               // offset of the character map in use, and its format: 4 or 12
    int cmap_format;
    u32 kern_pairs, kern_count;                             // from the old "kern" table
    u32 gpos_lookups[8];                                    // from "GPOS": offsets of the kerning lookups
    int gpos_lookup_count;
    struct { u32 glyphs, global_subrs, local_subrs, fd_array, fd_select; } cff_at;  // offsets; the last two only in CID-keyed fonts
    int glyph_count, units_per_em, metric_count, axis_count;
    bool long_loca, italic, monospace;
    int ascent, descent, x_height, cap_height;              // font units; descent is negative
    int weight;                                             // 100 to 900
    int weight_axis, weight_min, weight_max;                // variable fonts; weight_axis -1: none
    float weight_position;                                  // of the instance in use, on the font's scale from -1 to 1
} Font;

// Picks font number `index` out of a collection; a plain font is number 0. The Font keeps pointing into `data`.
bool font_open(Font *f, FontData data, int index, Err *err);
int font_collection_size(FontData data);                    // 1 for a plain font
bool font_file_name(const char *name);                      // whether a file of this name can be a font
void font_set_weight(Font *f, int weight);                  // variable fonts only

u32 font_glyph(const Font *f, u32 codepoint);               // 0: not in this font
float font_advance(const Font *f, u32 glyph);               // font units, like everything below
float font_kerning(const Font *f, u32 left, u32 right);

typedef enum { SEGMENT_MOVE, SEGMENT_LINE, SEGMENT_QUAD, SEGMENT_CUBIC } SegmentKind;
typedef struct { SegmentKind kind; float x[3], y[3]; } Segment;  // the last used point is the end; y points up
typedef struct { Segment *at; int count, room; Arena *arena; } Outline;
bool font_outline(const Font *f, u32 glyph, Arena *a, Outline *out);  // false when there is nothing to draw

typedef struct { float x0, y0, x1, y1; } FontBox;
FontBox outline_box(const Outline *o);                      // around all points, control points included

// The system's font files: font_files_linux.c and font_files_windows.c.
void font_files(Arena *a, StrList *out);                    // full paths
bool font_map(const char *path, FontData *out);             // read-only memory mapping
void font_unmap(FontData data);
