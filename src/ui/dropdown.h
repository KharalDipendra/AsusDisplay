// The menu of an open dropdown. At most one is open.
#pragma once
#include "hits.h"
#include "base/types.h"

typedef struct {
    // Id of the dropdown, or 0.
    u32 open;
    // Number of an option, or -1.
    int highlighted;
    // Whether to scroll to the highlighted option once it has a place, and what its id is.
    bool reveal;
    u32 reveal_id;
} Menu;

// The menu or its dropdown. `hit` may be NULL.
bool menu_has(const Menu *menu, const Hit *hit);
// `take`: whether an event may be taken.
void menu_next_frame(Menu *menu, bool take);
// After painting: scrolls it, and closes one that is gone.
void menu_match_picture(Ui *ui);
