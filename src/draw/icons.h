// The icon set: single-colour shapes on a 16 by 16 grid (the logo on 24 by 24), kept as SVG path
// data.
#pragma once
#include "base/types.h"

typedef enum {
    ICON_NONE,
    ICON_LOGO,
    ICON_SUN,
    ICON_DROP,
    ICON_CROSSHAIR,
    ICON_SHIELD,
    ICON_GLASSES,
    ICON_PIP,
    ICON_KEYBOARD,
    ICON_MONITOR,
    ICON_LIGHTBAR,
    ICON_DIAL,
    ICON_BATTERY,
    ICON_LAYERS,
    ICON_GEAR,
    ICON_REFRESH,
    ICON_UNDO,
    ICON_CHEVRON,
    ICON_CHECK,
    ICON_IDENTIFY,
    ICON_MINIMIZE,
    ICON_MAXIMIZE,
    ICON_RESTORE,
    ICON_CLOSE,
    ICON_COUNT
} Icon;

// Coverage of the icon drawn `size` pixels wide and high: size * size bytes, kept for the life of
// the program. NULL for a size below 1 or above 256.
const u8 *icon_mask(Icon icon, int size);
