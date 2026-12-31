// What the rows of a card share with other files.
#pragma once
#include "box.h"

// Before every row of a card: all but the first have a line above them.
void row_begin(Ui *ui);
void ui_pill(Ui *ui, const char *label, Color color, float size, Pad pad);
