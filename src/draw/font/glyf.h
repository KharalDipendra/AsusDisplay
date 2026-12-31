// TrueType outlines, from the table "glyf". A simple glyph is a list of points; a composite glyph
// is put together from others, its components.
#pragma once
#include "font.h"
#include "base/arena.h"

typedef struct {
    float x, y;
    bool on_curve, ends_contour;
} GlyphPoint;

// After the points, `at` always has room for four more that the specification calls phantom points.
// They are not drawn, but variations move them, and with them the glyph's width.
typedef struct {
    GlyphPoint *at;
    int count;
} GlyphPoints;
enum { PHANTOM_LEFT, PHANTOM_RIGHT, PHANTOM_TOP, PHANTOM_BOTTOM, PHANTOM_COUNT };

bool glyf_outline(const Font *f, u32 glyph, Outline *out);

// The points of a simple glyph, or the places of a composite glyph's components: whatever
// variations can move.
GlyphPoints glyf_movable_points(const Font *f, u32 glyph, Arena *a);
