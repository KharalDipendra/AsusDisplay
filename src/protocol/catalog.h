// Every setting the program knows: its name, its VCP code, its choices, and which monitors it applies to.
#pragma once
#include "protocol.h"

enum {
    VCP_BRIGHTNESS = 0x10, VCP_CONTRAST = 0x12, VCP_COLOR_TEMP = 0x14, VCP_RED_GAIN = 0x16, VCP_GREEN_GAIN = 0x18, VCP_BLUE_GAIN = 0x1A,
    VCP_INPUT = 0x60, VCP_VOLUME = 0x62, VCP_GAMMA = 0x72, VCP_MCU_FIRMWARE = 0x79, VCP_SHARPNESS = 0x87, VCP_SATURATION = 0x8A,
    VCP_HUE = 0x90, VCP_ORIENTATION = 0xAA, VCP_USAGE_HOURS = 0xC0, VCP_OSD_LANGUAGE = 0xCC, VCP_BATTERY = 0xD5, VCP_POWER = 0xD6,
    VCP_PD_IN = 0xD8, VCP_PD_OUT = 0xD9, VCP_MODE = 0xDC, VCP_HDR = 0xE2, VCP_PROART_PRESET = 0xE3, VCP_BLUE_LIGHT = 0xE6,
    VCP_OSD_OPERATE = 0xEB, VCP_RESET_MODE = 0xEC, VCP_VERSION = 0xEF, VCP_HDR_LEGACY = 0xF8, VCP_SYSTEM_SWITCHES = 0xFC,
    VCP_TOGGLES = 0xFD, VCP_FIRMWARE = 0xFF,
    VCP_OLD_BLUE_LIGHT = 0xF0, VCP_OLD_CROSSHAIR = 0xEC,  // what these codes mean on monitors with the old layout
};

// ---------------------------------------------------------------- models

typedef enum { LINE_GAMING, LINE_MAINSTREAM, LINE_PORTABLE, LINE_PROART, LINE_UNKNOWN } ProductLine;

const char *bare_model(const char *model);        // without a leading "ASUS " or "ROG "; points into `model`
bool model_is(const char *model, const char *name);  // same model, whatever the case, brand prefix and padding
ProductLine product_line(const char *model);
const char *product_line_name(ProductLine line);
bool is_oled(const char *model);
bool is_dock(const char *model);                  // spatial display docks (AirVision)
bool is_self_calibrating(const char *model);
bool usage_time_in_minutes(const char *model);    // most monitors count usage in hours
void format_usage_time(u16 raw, bool minutes, char out[24]);
bool is_asus_vendor(u16 id);                      // the vendor byte ASUS monitors put in 0xEF
static inline bool is_private_code(u8 code) { return code == VCP_MODE || (code >= 0xE0 && code <= 0xFD); }

// ---------------------------------------------------------------- features

typedef struct { u16 raw; const char *name, *label; } Choice;
typedef enum { KIND_CONTINUOUS, KIND_ENUM, KIND_TOGGLE, KIND_ACTION, KIND_INFO } Kind;
// ROG and ProArt monitors came with two layouts of the private codes. The new one reports vendor byte 2 in 0xEF.
typedef enum { TABLE_ANY, TABLE_NEW, TABLE_LEGACY } Table;

typedef struct {
    const char *key, *label, *group;
    const Choice *choices;
    const char *note;                // shown next to the control; NULL if none
    const u16 *need, *avoid;         // the monitor must (must not) list at least one of these values
    u16 choice_count, need_count, avoid_count;
    u16 mask;                        // bits of the value that belong to this setting
    u16 bit;                         // for toggles
    u8 code;
    u8 kind, table;                  // Kind, Table
    bool packed;                     // shares its code with another setting: write only the bits in `mask`
    bool hide_oled;
    bool force;                      // needs an explicit go-ahead
} Feature;

enum { MAX_FEATURES = 128 };

// Fills `out` in display order and returns the count. TABLE_ANY keeps both layouts.
size_t catalog_build(const char *model, Table table, Feature out[MAX_FEATURES]);
// Monitors made for the older "ASUS DisplayWidget" app (XG27UQ): their private codes mean different things.
size_t catalog_build_old(const char *model, Feature out[MAX_FEATURES]);
bool has_old_layout_modes(const u16 *modes, size_t n);
// How much further than its reported limit an old-layout crosshair can go.
u16 old_crosshair_extra(const char *model, u16 crosshair);

int group_rank(const char *group);
const char *kind_name(Kind kind);
const Choice *feature_choice(const Feature *f, u16 value);
// Some sliders count 0 to 5 or 0 to 10 inside the monitor but are shown as 0 to 100 on screen.
u16 display_scale(const Feature *f, ProductLine line, bool new_table, u16 max);
