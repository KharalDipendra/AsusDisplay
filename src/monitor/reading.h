// What a monitor answered for a setting, and how to show it.
#pragma once
#include "setting.h"
#include "bus/protocol.h"

// Why a setting can't be used now.
typedef enum {
    LOCK_NONE,
    // The monitor gives no reason. For a setting of the picture it is the picture mode.
    LOCK_BY_MODE,
    LOCK_UNEXPLAINED,
    LOCK_NEEDS_USER_TEMPERATURE,
    LOCK_NEEDS_DISTANCE,
} Lock;

// How the monitor's own menu shows the number it sends.
typedef enum {
    UNIT_PLAIN,
    // The menu's steps are bigger: `factor`.
    UNIT_TIMES,
    UNIT_FROM_ONE,
    // Steps of brightness that stand for nits.
    UNIT_NITS,
    UNIT_HOURS,
    UNIT_MINUTES,
} Unit;
typedef struct {
    Unit unit;
    u16 factor;
    // Step 1 is this many nits, and from `coarse_nits` on a step is 10 of them.
    u16 lowest_nits, coarse_nits;
} Scale;

typedef struct {
    // What came over the wire, for the whole code.
    Vcp raw;
    // This setting's own part.
    u16 value, max;
    Lock lock;
    Scale scale;
} Reading;

// In place of a value that the monitor does not give.
enum { UNREADABLE = -1 };

// The monitor itself does not give a value. With the other locks there is one.
bool reading_is_held_back(const Reading *r);

enum { READING_TEXT = 96 };

// Takes the answer apart. `lock` is as far as the answer itself tells.
Reading reading_from(const Setting *s, Vcp raw);
void reading_text(const Setting *s, const Reading *r, char out[READING_TEXT]);
// The numbers that go with the text: for a slider those of its own scale, for everything else, and
// for what the monitor holds back, what came over the wire.
Vcp reading_numbers(const Setting *s, const Reading *r);

// 0, 90, 180 or 270, or -1 when the monitor sent something else.
int orientation_degrees(u16 value);
// "MCM105" for 105, and "MCE098" for versions up to 100.
void firmware_label(u16 version, char out[12]);
