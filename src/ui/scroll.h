// Scrolling: how far each area is scrolled, and everything that scrolls one. Areas are remembered
// by their id, so a page is where it was when the person comes back to it.
#pragma once
#include "hits.h"
#include "base/types.h"

typedef struct {
    u32 id;
    // Pixels, like the next two.
    float offset;
    // The height of all that is in it, and of what shows.
    int content, view;
    u64 last_used;
} ScrollArea;

typedef struct {
    // The one that was not used for longest makes room for a new one.
    ScrollArea areas[32];
    u64 clock;
    // Where the bar's handle was taken, from its top.
    float bar_grip;
} Scrolling;

// Made when needed.
ScrollArea *scroll_area(Scrolling *scrolling, u32 id);
// Or as far as the content goes.
void scroll_to(ScrollArea *area, float offset);

// The bar on the right: what the mouse calls it, and where its handle is in an area at `at`. No
// width when everything fits.
u32 scroll_bar_id(u32 area);
Rect scroll_bar_handle(const ScrollArea *area, Rect at, float scale);
// When the button went down on one.
void scroll_bar_grab(Ui *ui);
// When the mouse moved after that.
void scroll_bar_drag(Ui *ui);

// False: there is nothing to scroll.
bool scroll_by_wheel(Ui *ui, u32 area, float lines);
// The page or dialog as a whole.
void scroll_by_key(Ui *ui, int key);
void scroll_into_view(Ui *ui, const Hit *hit);
