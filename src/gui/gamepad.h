// A gamepad as a remote control for the monitor's own menu: LB+RB+LT+RT switches that on, Start opens the menu.
#pragma once
#include "../base/base.h"

typedef struct { bool toggle, start, back, a, b, up, down, left, right; } Pad;  // toggle: all four shoulder buttons are down
typedef struct {
    Pad before;
    bool active;              // buttons are for the menu
    bool menu_open;
    u64 moved_at;
} PadRemote;

enum { PAD_MAX_OPS = 4 };
size_t pad_step(PadRemote *r, const Pad *now, u64 time_ms, u16 ops[PAD_MAX_OPS]);  // what to do in the menu, in order
int pad_timeout(const PadRemote *r, u64 time_ms);             // milliseconds until a held direction counts again, -1 if none is held

// gamepad_linux.c, gamepad_windows.c
bool gamepad_open(void);                                      // before the thread starts
void gamepad_wait(Pad *pad, int timeout_ms);                  // on the thread: until a button changes, or the time is up. -1 = no limit
void gamepad_interrupt(void);                                 // ends the wait, also one that begins later
void gamepad_close(void);                                     // after the thread has ended
