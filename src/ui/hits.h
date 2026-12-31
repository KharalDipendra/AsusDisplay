// Everything on the screen that the mouse or the keyboard can reach. It is written down while the
// frame is painted, so the next events meet the picture that the person sees.
#pragma once
#include "box.h"
#include "base/types.h"

// Higher ones shut out what is below them, except messages.
typedef enum {
    LAYER_PAGE,
    LAYER_MESSAGE,
    LAYER_MENU,
    LAYER_DIALOG,
    LAYER_DIALOG_MENU,
    LAYER_WINDOW_EDGE,
} Layer;

typedef enum { HIT_PLAIN, HIT_SLIDER, HIT_FIELD, HIT_SCROLL_AREA } HitKind;

typedef struct {
    HitKind kind;
    u32 id;
    // The whole box, and what the clips around it leave of it.
    Rect at, visible;
    Layer layer;
    Cursor cursor;
    bool focusable;
    // Id of the scroll area around it; for a scroll area, its own.
    u32 scroll;
} Hit;

typedef struct {
    // In the order they were painted.
    Hit *at;
    size_t count, room;
} Hits;

void hits_clear(Hits *hits);
void hits_release(Hits *hits);
void hits_add(Hits *hits, Hit hit);

// NULL when there is none. If there are several, the uppermost.
const Hit *hits_find(const Hits *hits, u32 id);
const Hit *hits_under(const Hits *hits, int x, int y);

// The lowest layer that the keyboard can reach: an open menu or dialog keeps it away from what is
// below.
Layer hits_lowest_reachable(const Hits *hits);
