// Windows on top of everything that let every click through and need no attention. Only Windows has
// them; on Linux these functions do nothing.
#pragma once
#include "base/types.h"
#include "draw/pixels.h"

typedef struct {
    // 0xRRGGBB.
    u32 background, border, text;
} BadgeColors;

// A number in the lower left corner of a screen, for two seconds. `screen` is the part of the
// desktop that the taskbar leaves free.
void overlay_identify(Rect screen, int number, BadgeColors colors);

// Darkens a screen, except for the window in use. NULL ends it.
void overlay_target_mode(const Rect *screen);
