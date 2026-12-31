#include "outline.h"
#include <string.h>

int segment_points(SegmentKind kind) {
    switch (kind) {
    case SEGMENT_QUAD: return 2;
    case SEGMENT_CUBIC: return 3;
    default: return 1;
    }
}

static void add_segment(Outline *o, Segment segment) {
    if (o->count == o->room) {
        int room = MAX(2 * o->room, 64);
        Segment *more = NEW_ARRAY(o->arena, Segment, room);
        if (o->count) memcpy(more, o->at, sizeof(Segment) * (size_t)o->count);
        o->at = more;
        o->room = room;
    }
    o->at[o->count++] = segment;
}

void outline_move(Outline *o, float x, float y) {
    add_segment(o, (Segment){SEGMENT_MOVE, {x}, {y}});
}

void outline_line(Outline *o, float x, float y) {
    add_segment(o, (Segment){SEGMENT_LINE, {x}, {y}});
}

void outline_quad(Outline *o, float cx, float cy, float x, float y) {
    add_segment(o, (Segment){SEGMENT_QUAD, {cx, x}, {cy, y}});
}

void outline_cubic(Outline *o, float c1x, float c1y, float c2x, float c2y, float x, float y) {
    add_segment(o, (Segment){SEGMENT_CUBIC, {c1x, c2x, x}, {c1y, c2y, y}});
}

OutlineBox outline_box(const Outline *o) {
    OutlineBox box = {1e9f, 1e9f, -1e9f, -1e9f};
    for (int i = 0; i < o->count; i++) {
        const Segment *segment = &o->at[i];
        for (int p = 0; p < segment_points(segment->kind); p++) {
            box.left = MIN(box.left, segment->x[p]);
            box.bottom = MIN(box.bottom, segment->y[p]);
            box.right = MAX(box.right, segment->x[p]);
            box.top = MAX(box.top, segment->y[p]);
        }
    }
    return box;
}
