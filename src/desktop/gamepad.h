// The gamepad: which buttons that matter to us are down. One thread at a time may use it.
#pragma once
#include "base/types.h"

typedef struct {
    // All four shoulder buttons are down.
    bool toggle;
    bool start, back, a, b, up, down, left, right;
} Pad;

// Before the thread starts that waits.
bool gamepad_open(void);
// Until a button changes, or the time is up; -1 is no limit.
void gamepad_wait(Pad *pad, int timeout_ms);
// From another thread: ends the wait, also one that begins later.
void gamepad_interrupt(void);
// After the thread has ended.
void gamepad_close(void);
