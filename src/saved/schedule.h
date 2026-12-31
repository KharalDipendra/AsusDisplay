// Brightness and profile by time of day.
#pragma once
#include "base/json.h"

typedef struct {
    const char *id, *name, *profile;
    u8 hour, minute;
    i32 brightness;
    bool enabled;
} ScheduleEntry; // NULL and -1 = not set
typedef struct {
    bool enabled;
    const char *monitor;
    ScheduleEntry *entries;
    size_t count;
} Schedule;

Schedule schedule_load(Arena *a);
bool schedule_save(const Schedule *s, Err *err);
bool parse_time(const char *text, u8 *hour, u8 *minute); // "HH:MM", 24-hour clock
const ScheduleEntry *schedule_active(const Schedule *s, int hour,
                                     int minute); // the entry in effect, or NULL
