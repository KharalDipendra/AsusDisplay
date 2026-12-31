// Which firmware a monitor runs, and how ASUS writes that.
#pragma once
#include "monitor.h"
#include "base/error.h"

// `mcu` is the second version of ProArt monitors that calibrate themselves: that of the calibration
// controller. 0 when there is none, or it does not tell.
bool monitor_firmware_versions(Monitor *m, u16 *version, u16 *mcu, Err *err);

// "MCM105" for 105, and "MCE098" for versions up to 100.
void firmware_label(u16 version, char out[12]);
