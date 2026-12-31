// What everything that can be clicked has in common.
#pragma once
#include "box.h"

#define DISABLED_OPACITY 0.4f

// A box to begin with. A disabled one has no id, so that mouse and keyboard cannot find it.
Box clickable_box(const Ui *ui, const char *id, bool disabled);
// Whether it was clicked; if so, the page is drawn again.
bool report_click(Ui *ui, Touch touch);
