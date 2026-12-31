#include "this_system.h"

const ThisSystem THIS_SYSTEM = {
    .target_mode = "Darkening everything but the active window works on Windows only.",
    .calibration = "External ASUS calibration binary is Windows-only; use DisplayCAL on Linux.",
    .shortcuts =
        "Works natively on X11; on Wayland bind `asusdisplay` CLI commands in your compositor.",
};
