// The table of settings: which ones each kind of monitor has, under which code, with which choices.
#pragma once
#include "model.h"
#include "setting.h"

// ASUS has given the codes 0xDC and 0xE0 to 0xFD three sets of meanings.
typedef enum {
    LAYOUT_UNKNOWN,
    // Table version 2, as VCP_VERSION tells.
    LAYOUT_NEW,
    LAYOUT_LEGACY,
    // Older gaming monitors such as the XG27UQ, which ASUS's DisplayWidget program was made for.
    LAYOUT_DISPLAYWIDGET,
} Layout;

// Fills `out` with this model's settings; NULL for those it does not have. Whether the monitor at
// hand has all of them, only its capabilities tell.
void catalog_settings(const Model *model, Layout layout, const Setting *out[SETTING_COUNT]);
