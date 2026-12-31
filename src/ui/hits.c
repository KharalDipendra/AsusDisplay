#include "hits.h"
#include "base/memory.h"
#include <stdlib.h>

void hits_clear(Hits *hits) {
    hits->count = 0;
}

void hits_release(Hits *hits) {
    free(hits->at);
    *hits = (Hits){0};
}

void hits_add(Hits *hits, Hit hit) {
    hits->at = grown_list(hits->at, &hits->room, hits->count + 1, sizeof(Hit));
    hits->at[hits->count++] = hit;
}

const Hit *hits_find(const Hits *hits, u32 id) {
    if (!id) return NULL;
    for (size_t i = hits->count; i--;)
        if (hits->at[i].id == id) return &hits->at[i];
    return NULL;
}

const Hit *hits_under(const Hits *hits, int x, int y) {
    for (size_t i = hits->count; i--;)
        if (rect_contains(hits->at[i].visible, x, y)) return &hits->at[i];
    return NULL;
}

Layer hits_lowest_reachable(const Hits *hits) {
    Layer highest = LAYER_PAGE;
    for (size_t i = 0; i < hits->count; i++) {
        Layer layer = hits->at[i].layer;
        if (layer != LAYER_WINDOW_EDGE && layer > highest) highest = layer;
    }
    return highest >= LAYER_MENU ? highest : LAYER_PAGE;
}
