// Portable monitors with a battery of their own (ZenScreen): deciding how bright the screen and how
// strong the power over USB-C should be. Nothing here talks to a monitor.
#pragma once
#include "reading.h"

// What the user chose. Thresholds are in percent.
typedef struct {
    // Keep the screen at half brightness while the battery is low.
    bool dim_when_low;
    u8 dim_threshold;
    // Pause charging when the battery is nearly full.
    bool pause_when_full;
    // Take less power from a laptop that runs on its own battery.
    bool spare_laptop;
    // Stop powering other devices while the battery is low.
    bool stop_power_out;
    u8 power_out_threshold;
    // Kept for the settings file. Nothing uses them.
    bool auto_dim, reduce_refresh;
} BatteryOptions;

enum { DEFAULT_BATTERY_THRESHOLD = 20 };

typedef struct {
    // Percent, the value of VCP_PD_IN and that of VCP_BRIGHTNESS; or UNREADABLE.
    i32 charge, power_in, brightness;
    // The levels it lists for the power it takes, in the high byte.
    const u16 *power_levels;
    size_t power_level_count;
    // The computer it hangs on.
    bool laptop_on_battery;
    u8 laptop_charge;
} BatteryReport;

// What was changed on one monitor, so that it can be put back.
typedef struct {
    bool is_dimmed, is_paused, is_power_out_stopped;
    // UNREADABLE when there is nothing to put back.
    i32 old_brightness, old_power_in;
} BatteryState;
#define BATTERY_UNTOUCHED ((BatteryState){.old_brightness = UNREADABLE, .old_power_in = UNREADABLE})

typedef struct {
    u8 code;
    u16 value;
} CodeWrite;
enum { BATTERY_WRITES_MAX = 8 };

// Returns how many writes are due, in the order in which they have to be made.
size_t battery_care(const BatteryOptions *options, BatteryState *state, const BatteryReport *report,
                    CodeWrite out[BATTERY_WRITES_MAX]);
