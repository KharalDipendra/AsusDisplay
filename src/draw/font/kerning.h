// Pairs of glyphs that stand closer together, or further apart, than their widths say. font.h has
// font_kerning().
#pragma once
#include "font.h"

// Finds the font's kerning, which is in the table "GPOS" or, in older fonts, in "kern".
void kerning_open(Font *f, FontTable gpos, FontTable kern);
