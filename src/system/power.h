// Whether the computer runs on its battery.
#pragma once
#include "base/types.h"

typedef struct {
    bool on_battery, has_battery;
    // Of the battery. 0 when there is none.
    u8 percent;
} PowerSource;
PowerSource power_source(void);
