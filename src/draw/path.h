// Turns outlines into masks with smooth edges: each pixel says how much of its area the shape
// covers, exactly.
//
//     Raster r;
//     raster_start(&r, arena, width, height);
//     raster_move(&r, 0, 0);
//     raster_line(&r, 10, 0);
//     raster_quad(&r, 10, 10, 0, 10);
//     raster_finish(&r, FILL_NONZERO, mask);
#pragma once
#include "base/arena.h"

typedef enum { FILL_NONZERO, FILL_EVENODD } FillRule;

// Coordinates are in pixels, y points down. What lies outside the mask is cut off correctly.
typedef struct {
    // `width` + 2 cells per row, see raster.c.
    float *area;
    int width, height;
    // The pen.
    float x, y;
    // Where the contour in progress began.
    float start_x, start_y;
} Raster;

void raster_start(Raster *r, Arena *a, int width, int height);
// Closes the contour before it.
void raster_move(Raster *r, float x, float y);
void raster_line(Raster *r, float x, float y);
void raster_quad(Raster *r, float cx, float cy, float x, float y);
void raster_cubic(Raster *r, float c1x, float c1y, float c2x, float c2y, float x, float y);
// Closes the last contour and writes width * height bytes, 0 to 255.
void raster_finish(Raster *r, FillRule rule, u8 *mask);

// How many straight pieces a curve needs so that nobody sees them. `bend` is the furthest it would
// stray from a single one, in pixels.
int curve_pieces(float bend);

// Adds the shape of an SVG path ("M8 1a.75.75 0 0 1 ..."), scaled and then moved. Stops at the
// first thing it does not know. See svg_path.c.
void raster_svg_path(Raster *r, const char *data, float scale, float dx, float dy);
