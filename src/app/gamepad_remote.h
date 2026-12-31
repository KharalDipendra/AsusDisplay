// A gamepad as a remote control for the monitor's own menu: LB+RB+LT+RT switches that on, Start
// opens the menu. gamepad_enable() starts and ends the thread that does it.
#pragma once
#include "base/types.h"
#include "desktop/gamepad.h"

typedef struct {
    Pad before;
    // The buttons are for the menu.
    bool active;
    bool menu_open;
    u64 moved_at;
} PadRemote;

// What to do in the menu now that the buttons are as `now` says, in order. Returns how many.
enum { PAD_MAX_OPS = 4 };
size_t pad_step(PadRemote *r, const Pad *now, u64 time_ms, u16 ops[PAD_MAX_OPS]);
// Milliseconds until a held direction counts again, -1 if none is held.
int pad_timeout(const PadRemote *r, u64 time_ms);
