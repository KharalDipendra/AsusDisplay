// The care for the batteries of portable monitors, as the person sets it up. The service saves it
// and acts on it.
#pragma once
#include "service/channel.h"

typedef struct {
    BatteryOptions options;
    // Answers from before the newest options are old.
    u32 request;
} BatteryView;

void battery_take(BatteryView *v, const Event *e);
void battery_set(BatteryView *v, const BatteryOptions *options);
