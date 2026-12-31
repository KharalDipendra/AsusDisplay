// lightbar_auto.json: when the light bar changes its preset by itself, and when it goes off.
#pragma once
#include "base/arena.h"
#include "base/error.h"

typedef enum { BAR_BY_HAND, BAR_BY_PROGRAM, BAR_BY_TIME } LightbarTrigger;
typedef enum { BAR_STAYS_ON, BAR_OFF_WITH_SCREEN, BAR_OFF_WITH_SUSPEND } LightbarOff;

// While a program runs whose name contains `process`.
typedef struct {
    const char *process, *preset;
    bool enabled;
} LightbarProgram;
// A time of day. A slot that ends before it starts runs over midnight.
typedef struct {
    u8 start_hour, start_minute, end_hour, end_minute;
    const char *preset;
    bool enabled;
} LightbarSlot;

typedef struct {
    LightbarTrigger trigger;
    LightbarOff off;
    LightbarProgram *programs;
    LightbarSlot *slots;
    size_t program_count, slot_count;
} LightbarRules;

// Everything off when the file is missing or damaged.
LightbarRules lightbar_rules_load(Arena *a);
bool lightbar_rules_save(const LightbarRules *rules, Err *err);
LightbarRules lightbar_rules_copy(Arena *a, const LightbarRules *rules);

// The first enabled slot for this time. NULL if there is none, or the trigger is another one.
const LightbarSlot *lightbar_active_slot(const LightbarRules *rules, int hour, int minute);
bool slot_contains(const LightbarSlot *slot, int minute_of_day);
