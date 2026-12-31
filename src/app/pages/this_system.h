// What the pages offer on this system and not on the other: Windows can lay something over all
// windows, and only there ASUS has its calibration program.
#pragma once
#include "base/types.h"

typedef struct {
    bool has_target_mode, has_calibration;
    // The explanations below the switch or button, and the one about shortcuts.
    const char *target_mode, *calibration, *shortcuts;
} ThisSystem;

// this_system_linux.c, this_system_windows.c
extern const ThisSystem THIS_SYSTEM;
