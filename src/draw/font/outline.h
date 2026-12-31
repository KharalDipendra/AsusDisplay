// The outline of a glyph: contours made of lines and curves, in font units. y points up.
#pragma once
#include "base/arena.h"

typedef enum { SEGMENT_MOVE, SEGMENT_LINE, SEGMENT_QUAD, SEGMENT_CUBIC } SegmentKind;

// Starts where the one before ended. Its last point is the end, the others are control points.
typedef struct {
    SegmentKind kind;
    float x[3], y[3];
} Segment;

// Needs only the arena to begin with.
typedef struct {
    Segment *at;
    int count, room;
    Arena *arena;
} Outline;

// How many points one has: 1 to 3.
int segment_points(SegmentKind kind);

// A move begins a contour.
void outline_move(Outline *o, float x, float y);
void outline_line(Outline *o, float x, float y);
void outline_quad(Outline *o, float cx, float cy, float x, float y);
void outline_cubic(Outline *o, float c1x, float c1y, float c2x, float c2y, float x, float y);

typedef struct {
    float left, bottom, right, top;
} OutlineBox;
// Around all points, control points included.
OutlineBox outline_box(const Outline *o);
