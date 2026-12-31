#include "power.h"
#include <windows.h>

PowerSource power_source(void) {
    SYSTEM_POWER_STATUS s;
    // The percentage is 255 when there is no battery.
    if (!GetSystemPowerStatus(&s) || s.BatteryLifePercent > 100) return (PowerSource){0};
    return (PowerSource){
        .on_battery = s.ACLineStatus != 1,
        .has_battery = true,
        .percent = s.BatteryLifePercent,
    };
}
