// A gamepad as a remote control for the monitor's own menu: LB+RB+LT+RT switches that on, Start
// opens the menu. It runs on a thread of its own, which passes the presses on to the service: that
// knows which monitor's menu is meant.
#pragma once
#include "desktop/gamepad.h"
#include "monitor/codes.h"

// Starts the thread, or ends it and waits for that.
void gamepad_enable(bool on);

// ---- what the thread decides (for the tests as well)

typedef struct {
    Pad before;
    // The buttons are for the menu.
    bool is_active;
    // When a direction counted last.
    u64 moved_at;
} PadRemote;

typedef struct {
    // To open the menu or to close it. Comes before the keys.
    bool menu;
    // In order: at most Enter, Back and a direction.
    MenuKey keys[3];
    size_t key_count;
} PadPresses;

// What was pressed when the buttons are as `now` says.
PadPresses pad_step(PadRemote *r, const Pad *now, u64 time_ms);
// Milliseconds until a held direction counts again, -1 if none is held.
int pad_timeout(const PadRemote *r, u64 time_ms);
