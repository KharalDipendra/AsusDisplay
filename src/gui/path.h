// Turns outlines into anti-aliased masks. Every pixel gets the exact share of its area that the shape covers.
#pragma once
#include "../base/base.h"

typedef enum { FILL_NONZERO, FILL_EVENODD } FillRule;

// Collects the signed area of each edge. Coordinates are in pixels with y pointing down; edges outside are cut off correctly.
typedef struct {
    float *area;                                            // width + 2 cells per row
    int width, height;
    float x, y, start_x, start_y;                           // pen position and where the current contour began
} Raster;

void raster_start(Raster *r, Arena *a, int width, int height);
void raster_move(Raster *r, float x, float y);              // closes the contour before it
void raster_line(Raster *r, float x, float y);
void raster_quad(Raster *r, float cx, float cy, float x, float y);
void raster_cubic(Raster *r, float c1x, float c1y, float c2x, float c2y, float x, float y);
void raster_close(Raster *r);
void raster_finish(Raster *r, FillRule rule, u8 *mask);     // width * height bytes, 0 to 255

// Adds the shape of an SVG path ("M8 1a.75.75 0 0 1 ..."), scaled and then moved. Stops at the first thing it does not know.
void raster_svg_path(Raster *r, const char *data, float scale, float dx, float dy);
