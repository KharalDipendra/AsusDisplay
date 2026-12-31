// zenscreen.json: how the app looks after portable monitors with a battery.
#pragma once
#include "base/error.h"
#include "monitor/battery_care.h"

// Everything off when the file is missing or damaged.
BatteryOptions battery_options_load(void);
bool battery_options_save(const BatteryOptions *options, Err *err);
