// Variable fonts: one file with all weights in it. The outlines are those of the default weight,
// and tables say how far to move each point for another one.
#pragma once
#include "font.h"
#include "glyf.h"
#include "base/arena.h"

// Finds the weight axis. `fvar` is the table with the axes.
void variations_open(Font *f, FontTable fvar);

// Moves the points, phantom ones included, to where they are at the weight in use. `contours`:
// whether the points are on contours, which the places of components are not.
void apply_variations(const Font *f, u32 glyph, GlyphPoints points, bool contours, Arena *a);
