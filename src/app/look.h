// What the active monitor and the system's displays mean for how things look: the colours of the
// theme, the screen that target mode darkens, and the numbers on the screens.
#pragma once
#include "computer_view.h"
#include "monitors_view.h"
#include "ui/theme.h"

// "Auto" follows the kind of monitor. `active` may be NULL.
PaletteName palette_for(Theme theme, const MonitorView *active);
// The part of its screen that is free for windows. Its width is 0 when there is nothing to darken:
// target mode is for OLED monitors.
Rect screen_to_darken(const ComputerView *computer, const MonitorView *active);
// Shows a big number on every screen (Windows).
void number_the_screens(const ComputerView *computer, PaletteName palette);
