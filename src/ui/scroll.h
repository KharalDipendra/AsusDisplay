// Scrolling: how far each area is scrolled, and everything that scrolls one. Areas are remembered
// by their id, so a page is where it was when the person comes back to it.
#pragma once
#include "hits.h"
#include "base/types.h"

typedef struct {
    u32 id;
    float offset;      // pixels, like the next two
    int content, view; // the height of all that is in it, and of what shows
    u64 last_used;
} ScrollArea;

typedef struct {
    ScrollArea areas[32]; // the one that was not used for longest makes room for a new one
    u64 clock;
    float bar_grip; // where the bar's handle was taken, from its top
} Scrolling;

ScrollArea *scroll_area(Scrolling *scrolling, u32 id); // made when needed
void scroll_to(ScrollArea *area, float offset);        // or as far as the content goes

// The bar on the right: what the mouse calls it, and where its handle is in an area at `at`. No
// width when everything fits.
u32 scroll_bar_id(u32 area);
Rect scroll_bar_handle(const ScrollArea *area, Rect at, float scale);
void scroll_bar_grab(Ui *ui); // when the button went down on one
void scroll_bar_drag(Ui *ui); // when the mouse moved after that

bool scroll_by_wheel(Ui *ui, u32 area, float lines); // false: there is nothing to scroll
void scroll_by_key(Ui *ui, int key);                 // the page or dialog as a whole
void scroll_into_view(Ui *ui, const Hit *hit);
