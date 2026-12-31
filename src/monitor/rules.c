#include "rules.h"
#include "codes.h"
#include "base/text.h"
#include <string.h>

// ---- effects

static bool is_factory_reset(u8 code) {
    return code == VCP_RESET_ALL || code == VCP_RESET_LUMINANCE || code == VCP_RESET_GEOMETRY
           || code == VCP_RESET_COLOR || code == VCP_RESET_TV;
}

u8 rules_mode_code(ProductLine line) {
    return line == LINE_PROART ? VCP_PROART_PRESET : VCP_MODE;
}
bool rules_is_hlg_preset(ProductLine line, u8 code, u16 value) {
    return line == LINE_PROART && code == VCP_PROART_PRESET && (value == 0x11FF || value == 0x12FF);
}

static Effect reach_codes(const u8 *codes, size_t count, u16 rest_ms, u16 settle_ms) {
    Effect e = {.reach = REACH_CODES, .rest_ms = rest_ms, .settle_ms = settle_ms};
    for (size_t i = 0; i < count; i++)
        codes_add(&e.codes, codes[i]);
    return e;
}
#define REACHES(rest_ms, settle_ms, ...) \
    reach_codes((const u8[]){__VA_ARGS__}, sizeof((const u8[]){__VA_ARGS__}), rest_ms, settle_ms)

// The item moves, and so do the limits of where it can be. It can also switch another one off.
static Effect gameplus_effect(u8 code) {
    static const u8 ALL[] = {VCP_DW_CROSSHAIR,   VCP_DW_TIMER,       VCP_DW_FPS_COUNTER,
                             VCP_DW_CROSSHAIR_X, VCP_DW_CROSSHAIR_Y, VCP_DW_TIMER_X,
                             VCP_DW_TIMER_Y};
    Effect e = code == VCP_DW_CROSSHAIR ? REACHES(0, 300, VCP_DW_CROSSHAIR_X, VCP_DW_CROSSHAIR_Y)
                                        : REACHES(0, 300, VCP_DW_TIMER_X, VCP_DW_TIMER_Y);
    for (size_t i = 0; i < COUNT(ALL); i++)
        codes_add(&e.doubtful, ALL[i]);
    return e;
}

static Effect displaywidget_effect(u8 code) {
    switch (code) {
    case VCP_DW_BLUE_LIGHT: return REACHES(100, 0, VCP_BRIGHTNESS, VCP_BLUE_GAIN);
    case VCP_DW_CROSSHAIR:
    case VCP_DW_TIMER:
    case VCP_DW_FPS_COUNTER: return gameplus_effect(code);
    default: return (Effect){0};
    }
}

static Effect current_effect(ProductLine line, u8 code, u16 changed) {
    switch (code) {
    case VCP_RESET_MODE: return (Effect){.reach = REACH_EVERYTHING, .settle_ms = 300};
    case VCP_BLUE_LIGHT: return REACHES(100, 0, VCP_BRIGHTNESS, VCP_BLUE_GAIN);
    // One switches the other off.
    case VCP_ELMB: return REACHES(0, 0, VCP_SWITCHES);
    case VCP_SWITCHES:
        if (line != LINE_PROART && changed & 0x0001) return REACHES(0, 0, VCP_ELMB);
        return (Effect){0};
    default: return (Effect){0};
    }
}

Effect rules_effect(Layout layout, ProductLine line, u8 code, u16 was, u16 value) {
    if (code == VCP_MODE || code == rules_mode_code(line))
        return (Effect){.reach = REACH_PICTURE, .rest_ms = 150, .reports_late = true};
    if (is_factory_reset(code)) return (Effect){.reach = REACH_EVERYTHING, .settle_ms = 300};
    if (code == VCP_COLOR_TEMP) return REACHES(0, 0, VCP_RED_GAIN, VCP_GREEN_GAIN, VCP_BLUE_GAIN);
    return layout == LAYOUT_DISPLAYWIDGET ? displaywidget_effect(code)
                                          : current_effect(line, code, was ^ value);
}

bool effect_touches(const Effect *e, const Setting *s) {
    switch (e->reach) {
    case REACH_ITSELF: return false;
    case REACH_CODES: return codes_have(&e->codes, s->code) || codes_have(&e->doubtful, s->code);
    case REACH_PICTURE: return setting_group(s->id) <= GROUP_GAMING;
    case REACH_EVERYTHING: return true;
    }
    return true;
}

// ---- without a monitor

bool rules_is_command(SettingId id) {
    return id == SETTING_OSD_KEYS || id == SETTING_GAMEPLUS_POSITION || id == SETTING_RESET;
}

bool rules_brings_values(SettingId id) {
    return id == SETTING_MODE || id == SETTING_COLOR_SPACE || id == SETTING_COLOR_TEMP;
}

bool rules_outdates_picture(SettingId id) {
    return rules_brings_values(id) || id == SETTING_BLUE_LIGHT || id == SETTING_RESET;
}

// ---- what may be written

const char *rules_refusal(SettingId id) {
    if (id != SETTING_ELMB) return NULL;
    return "The monitor didn't turn ELMB on. It requires a supported fixed refresh rate "
           "(e.g. 120 Hz on OLEDs) and HDR off.";
}

static bool is_in(const u16 *values, size_t count, u16 value) {
    for (size_t i = 0; i < count; i++)
        if (values[i] == value) return true;
    return false;
}
static bool has_hdr_groups(const u16 *values, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (values[i] > 0xFF && !(values[i] & 0xFF)) return true;
    return false;
}

// Choices are listed whole, by their high byte or by their low one, depending on the setting.
bool rules_lists_choice(const Setting *s, ProductLine line, u16 raw, const u16 *values,
                        size_t count) {
    u16 low = raw & 0x00FF, group = raw & 0xFF00;
    if (!count || is_in(values, count, raw)) return true;
    // HDR modes come in groups, which are listed on their own.
    if (s->id == SETTING_HDR)
        return is_in(values, count, low)
               && (!group || !has_hdr_groups(values, count) || is_in(values, count, group));
    bool is_preset = s->id == SETTING_MODE && line == LINE_PROART;
    if (s->mask == 0xFF00 || is_preset) return is_in(values, count, raw >> 8);
    return s->mask == 0x00FF && is_in(values, count, low);
}

bool rules_is_off_limits(Layout layout, const Setting *const settings[SETTING_COUNT], u8 code) {
    static const u8 NEVER[] = {VCP_POWER, VCP_HDR, VCP_GAMEPLUS_POSITION, VCP_OSD_KEYS,
                               VCP_RESET_MODE};
    if (layout != LAYOUT_DISPLAYWIDGET)
        return is_factory_reset(code) || memchr(NEVER, code, sizeof NEVER)
               || (layout == LAYOUT_LEGACY && code == VCP_LEGACY_HDR);
    // There any code that is not a known setting could be anything.
    for (SettingId id = 0; id < SETTING_COUNT; id++)
        if (settings[id] && settings[id]->code == code && setting_is_changeable(settings[id]))
            return false;
    return true;
}

// ---- stands, batteries and power

bool rules_can_be_turned(const Model *model) {
    return model->line == LINE_PORTABLE || model->line == LINE_PROART;
}
bool rules_may_have_battery(const Model *model) {
    return model->line == LINE_PORTABLE;
}

bool rules_is_off(u16 power) {
    enum { STANDBY = 4, OFF = 5 };
    return power == STANDBY || power == OFF;
}
bool rules_is_charge(u16 raw) {
    return raw <= 100;
}

// ---- odd numbers

u16 rules_crosshair_extra(const Model *model, u16 crosshair) {
    enum { RED_DIAL = 1, GREEN_DIAL = 2 };
    bool is_dial = crosshair == RED_DIAL || crosshair == GREEN_DIAL;
    return is_dial && str_findi(model->name, "XG27UQ") ? 52 : 0;
}

u16 rules_menu_step(const Setting *s, Layout layout, ProductLine line, u16 max) {
    bool proart = line == LINE_PROART, mainstream = line == LINE_MAINSTREAM;
    switch (s->id) {
    case SETTING_SAT_RED:
    case SETTING_SAT_YELLOW:
    case SETTING_SAT_GREEN:
    case SETTING_SAT_BLUE: return mainstream && max <= 10 ? 10 : 1;
    case SETTING_SHARPNESS: return proart && max <= 10 ? 10 : 1;
    case SETTING_OVERDRIVE:
        return layout != LAYOUT_DISPLAYWIDGET && max <= 5
                       && (proart || mainstream || layout == LAYOUT_LEGACY)
                   ? 20
                   : 1;
    case SETTING_SIGNAL: return proart && max > 0 && max < 100 ? 10 : 1;
    default: return 1;
    }
}

bool rules_are_displaywidget_modes(const u16 *modes, size_t count) {
    // Racing, RTS/RPG and FPS. The other layouts never list these numbers.
    enum { FIRST = 0x11, LAST = 0x13 };
    int seen = 0;
    for (size_t i = 0; i < count; i++)
        if (modes[i] >= FIRST && modes[i] <= LAST) seen |= 1 << (modes[i] - FIRST);
    return seen == 7;
}

bool rules_is_asus_vendor(u16 vendor) {
    static const u8 RANGES[][2] = {{0x1A, 0x1A}, {0x55, 0x58}, {0x66, 0x69}, {0x77, 0x7A},
                                   {0x88, 0x8B}, {0x99, 0x9C}, {0xA0, 0xA3}, {0xB1, 0xB4},
                                   {0xC2, 0xC5}, {0xD3, 0xD6}, {0xE4, 0xE7}, {0xF5, 0xF8}};
    for (size_t i = 0; i < COUNT(RANGES); i++)
        if (vendor >= RANGES[i][0] && vendor <= RANGES[i][1]) return true;
    return false;
}
