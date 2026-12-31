// Brightness and profile by time of day.
#pragma once
#include "base/arena.h"
#include "base/error.h"

enum { KEEP_BRIGHTNESS = -1 };

typedef struct {
    const char *id, *name;
    u8 hour, minute;
    // One of the two: NULL and KEEP_BRIGHTNESS when not set.
    const char *profile;
    i32 brightness;
    bool enabled;
} ScheduleEntry;
typedef struct {
    bool enabled;
    // A model, or NULL for all.
    const char *monitor;
    ScheduleEntry *at;
    size_t count;
} Schedule;

Schedule schedule_load(Arena *a);
bool schedule_save(const Schedule *s, Err *err);
Schedule schedule_copy(Arena *a, const Schedule *s);

// The entry in effect at this time: the last one before it, if need be yesterday's. NULL for none.
const ScheduleEntry *schedule_active(const Schedule *s, int hour, int minute);
