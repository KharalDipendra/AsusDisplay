// lightbar_auto.json: when the light bar changes its preset by itself, and when it goes off.
#pragma once
#include "base/arena.h"
#include "base/error.h"

typedef enum { BAR_AUTO_NONE, BAR_AUTO_APPS, BAR_AUTO_SCHEDULE } LightbarAuto;
typedef enum { BAR_OFF_NONE, BAR_OFF_WITH_SCREEN, BAR_OFF_WITH_SUSPEND } LightbarAutoOff;

// While a program runs whose name contains `process`.
typedef struct {
    const char *process, *preset;
    bool enabled;
} LightbarAppRule;
// A time of day. A slot that ends before it starts runs over midnight.
typedef struct {
    u8 start_hour, start_minute, end_hour, end_minute;
    const char *preset;
    bool enabled;
} LightbarSlot;

typedef struct {
    LightbarAuto mode;
    LightbarAutoOff auto_off;
    LightbarAppRule *rules;
    LightbarSlot *slots;
    size_t rule_count, slot_count;
} LightbarConfig;

// Everything off when the file is missing or damaged.
LightbarConfig lightbar_config_load(Arena *a);
bool lightbar_config_save(const LightbarConfig *config, Err *err);

// The first enabled slot for this time, or NULL if there is none or the mode is another one.
const LightbarSlot *lightbar_active_slot(const LightbarConfig *config, int hour, int minute);
bool slot_contains(const LightbarSlot *slot, int minute_of_day);
