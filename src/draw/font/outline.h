// The outline of a glyph: contours made of lines and curves, in font units. y points up.
#pragma once
#include "base/arena.h"

typedef enum { SEGMENT_MOVE, SEGMENT_LINE, SEGMENT_QUAD, SEGMENT_CUBIC } SegmentKind;

// Starts where the one before ended. Its last point is the end, the others are control points.
typedef struct {
    SegmentKind kind;
    float x[3], y[3];
} Segment;

typedef struct {
    Segment *at;
    int count, room;
    Arena *arena;
} Outline; // needs only the arena to begin with

int segment_points(SegmentKind kind); // 1 to 3

void outline_move(Outline *o, float x, float y); // begins a contour
void outline_line(Outline *o, float x, float y);
void outline_quad(Outline *o, float cx, float cy, float x, float y);
void outline_cubic(Outline *o, float c1x, float c1y, float c2x, float c2y, float x, float y);

typedef struct {
    float left, bottom, right, top;
} OutlineBox;
OutlineBox outline_box(const Outline *o); // around all points, control points included
