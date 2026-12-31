// CFF outlines, the kind that OpenType fonts take from PostScript: the table "CFF " in cff.c, and
// the programs that draw the glyphs, called charstrings, in charstring.c.
#pragma once
#include "font.h"
#include "base/types.h"

// Finds what is in f->cff.table.
bool cff_open(Font *f);
bool cff_outline(const Font *f, u32 glyph, Outline *out);

// An INDEX is a numbered list of byte strings. An `index` of 0 is an empty one, and an item that is
// not there has a length of 0.
FontTable cff_index_item(const Font *f, u32 index, u32 item);
u32 cff_index_count(const Font *f, u32 index);

// The whole numbers that DICTs and charstrings write alike. `first` is their first byte: 28, or 32
// to 254. Moves `at` past the rest.
int cff_integer(const Font *f, u32 first, u64 *at);
enum { CFF_SHORT_INTEGER = 28 };

// Offset of the subroutines that only this glyph's part of the font uses. 0: none.
u32 cff_glyph_subrs(const Font *f, u32 glyph);
