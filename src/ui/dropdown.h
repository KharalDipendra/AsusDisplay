// The menu of an open dropdown. At most one is open.
#pragma once
#include "hits.h"
#include "base/types.h"

typedef struct {
    u32 open;        // id of the dropdown, or 0
    int highlighted; // number of an option, or -1
    // Whether to scroll to the highlighted option once it has a place, and what its id is.
    bool reveal;
    u32 reveal_id;
} Menu;

bool menu_has(const Menu *menu, const Hit *hit); // the menu or its dropdown. `hit` may be NULL
void menu_next_frame(Menu *menu, bool take);     // `take`: whether an event may be taken
void menu_match_picture(Ui *ui); // after painting: scrolls it, and closes one that is gone
