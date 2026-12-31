// What a setting is. The program knows about a hundred of them, each under one SettingId and one
// key on every monitor; which code, range and choices it has on a given model is in catalog.c.
#pragma once
#include "base/types.h"

// ---- every setting

typedef enum {
    GROUP_PICTURE,
    GROUP_COLOR,
    GROUP_HDR,
    GROUP_GAMING,
    GROUP_GAMEPLUS,
    GROUP_OLED_CARE,
    GROUP_SPATIAL,
    GROUP_SYSTEM,
    GROUP_PIP,
    GROUP_OSD,
    GROUP_INFO,
} Group;

// What is true of a setting on every monitor.
enum {
    // About the picture, so monitors of the same model can be kept alike in it.
    COPIED = 1 << 0,
    // Undo and Revert leave it alone: what is plugged in, how the monitor's own buttons and menu
    // behave, and reminders.
    NOT_UNDONE = 1 << 1,
    // The monitor sends nonsense as its maximum.
    MAX_IS_NOISE = 1 << 2,
};

// X(id, key, group, traits), in the order in which lists show them.
#define SETTINGS(X)                                                                    \
    X(BRIGHTNESS, "brightness", PICTURE, COPIED)                                       \
    X(CONTRAST, "contrast", PICTURE, COPIED)                                           \
    X(COLOR_TEMP, "color-temp", PICTURE, COPIED)                                       \
    X(GAMMA, "gamma", PICTURE, COPIED)                                                 \
    X(SHARPNESS, "sharpness", PICTURE, COPIED)                                         \
    X(SATURATION, "saturation", PICTURE, COPIED)                                       \
    X(HUE, "hue", PICTURE, COPIED)                                                     \
    X(MODE, "mode", PICTURE, COPIED | MAX_IS_NOISE)                                    \
    X(DYNAMIC_DIMMING, "dynamic-dimming", PICTURE, COPIED)                             \
    X(SHADOW_BOOST, "shadow-boost", PICTURE, COPIED)                                   \
    X(BLUE_LIGHT, "blue-light", PICTURE, COPIED)                                       \
    X(ASCR, "ascr", PICTURE, COPIED)                                                   \
    X(PRESET_LOCK, "preset-lock", PICTURE, 0)                                          \
    X(UNIFORMITY_COMPENSATION, "uniformity-compensation", PICTURE, 0)                  \
    X(BACKLIGHT, "backlight", PICTURE, COPIED)                                         \
    X(SIGNAL, "signal", PICTURE, COPIED)                                               \
    X(RED, "red", COLOR, COPIED)                                                       \
    X(GREEN, "green", COLOR, COPIED)                                                   \
    X(BLUE, "blue", COLOR, COPIED)                                                     \
    X(SAT_RED, "sat-red", COLOR, 0)                                                    \
    X(SAT_YELLOW, "sat-yellow", COLOR, 0)                                              \
    X(SAT_GREEN, "sat-green", COLOR, 0)                                                \
    X(SAT_CYAN, "sat-cyan", COLOR, 0)                                                  \
    X(SAT_BLUE, "sat-blue", COLOR, 0)                                                  \
    X(SAT_MAGENTA, "sat-magenta", COLOR, 0)                                            \
    X(COLOR_SPACE, "color-space", COLOR, COPIED)                                       \
    X(INPUT_RANGE, "input-range", COLOR, COPIED)                                       \
    X(OFFSET_RED, "offset-red", COLOR, COPIED)                                         \
    X(OFFSET_GREEN, "offset-green", COLOR, COPIED)                                     \
    X(OFFSET_BLUE, "offset-blue", COLOR, COPIED)                                       \
    X(HDR, "hdr", HDR, NOT_UNDONE)                                                     \
    X(HDR_PREVIEW, "hdr-preview", HDR, 0)                                              \
    X(OVERDRIVE, "od", GAMING, COPIED)                                                 \
    X(VRR, "vrr", GAMING, 0)                                                           \
    X(ELMB, "elmb", GAMING, 0)                                                         \
    X(CROSSHAIR, "crosshair", GAMEPLUS, 0)                                             \
    X(CROSSHAIR_X, "crosshair-x", GAMEPLUS, 0)                                         \
    X(CROSSHAIR_Y, "crosshair-y", GAMEPLUS, 0)                                         \
    X(TIMER, "timer", GAMEPLUS, 0)                                                     \
    X(DISPLAY_ALIGNMENT, "display-alignment", GAMEPLUS, 0)                             \
    X(GAMEPLUS_POSITION, "gameplus-position", GAMEPLUS, 0)                             \
    X(FPS_COUNTER, "fps-counter", GAMEPLUS, 0)                                         \
    X(TIMER_X, "timer-x", GAMEPLUS, 0)                                                 \
    X(TIMER_Y, "timer-y", GAMEPLUS, 0)                                                 \
    X(SNIPER, "sniper", GAMEPLUS, 0)                                                   \
    X(PROXIMITY_DISTANCE, "proximity-distance", OLED_CARE, NOT_UNDONE)                 \
    X(PROXIMITY_TIMER, "proximity-timer", OLED_CARE, NOT_UNDONE)                       \
    X(CLEANING_REMINDER, "pixel-clean-reminder", OLED_CARE, NOT_UNDONE | MAX_IS_NOISE) \
    X(SCREEN_MOVE, "screen-move", OLED_CARE, NOT_UNDONE | MAX_IS_NOISE)                \
    X(SCREEN_SAVER, "screen-saver", OLED_CARE, 0)                                      \
    X(PIXEL_CLEANING, "pixel-cleaning", OLED_CARE, 0)                                  \
    X(LOGO_DETECTION, "auto-logo-brightness", OLED_CARE, 0)                            \
    X(UNIFORM_BRIGHTNESS, "uniform-brightness", OLED_CARE, 0)                          \
    X(TASKBAR_DETECTION, "taskbar-detection", OLED_CARE, 0)                            \
    X(BOUNDARY_DETECTION, "boundary-detection", OLED_CARE, 0)                          \
    X(OUTER_DIMMING, "outer-dimming", OLED_CARE, 0)                                    \
    X(GLOBAL_DIMMING, "global-dimming", OLED_CARE, 0)                                  \
    X(ELECTROCHROMIC, "electrochromic", SPATIAL, 0)                                    \
    X(SCREEN_SIZE, "screen-size", SPATIAL, 0)                                          \
    X(SCREEN_DISTANCE, "screen-distance", SPATIAL, 0)                                  \
    X(LEVEL_ROLL, "level-roll", SPATIAL, 0)                                            \
    X(LEVEL_YAW, "level-yaw", SPATIAL, 0)                                              \
    X(LEVEL_PITCH, "level-pitch", SPATIAL, 0)                                          \
    X(TEXT_OPTIMIZATION, "text-opt", SPATIAL, 0)                                       \
    X(SIDE_VIEW, "side-view", SPATIAL, 0)                                              \
    X(MODE_3D, "3d-mode", SPATIAL, 0)                                                  \
    X(EFFECT_3D, "3d-effect", SPATIAL, 0)                                              \
    X(ASPECT_RATIO, "aspect-ratio", SPATIAL, 0)                                        \
    X(AUTO_TRANSPARENCY, "spatial-auto-transparency", SPATIAL, 0)                      \
    X(OVERCLOCKING, "spatial-overclocking", SPATIAL, 0)                                \
    X(STABILIZER, "spatial-stabilizer", SPATIAL, 0)                                    \
    X(SPATIAL_LOCK, "spatial-lock", SPATIAL, 0)                                        \
    X(FRAME_BOOST, "spatial-frame-boost", SPATIAL, 0)                                  \
    X(VOLUME, "volume", SYSTEM, NOT_UNDONE)                                            \
    X(INPUT, "input", SYSTEM, NOT_UNDONE | MAX_IS_NOISE)                               \
    X(ORIENTATION, "orientation", SYSTEM, 0)                                           \
    X(LANGUAGE, "language", SYSTEM, NOT_UNDONE | MAX_IS_NOISE)                         \
    X(POWER, "power", SYSTEM, NOT_UNDONE | MAX_IS_NOISE)                               \
    X(BATTERY, "battery", SYSTEM, 0)                                                   \
    X(PD_IN, "pd-in", SYSTEM, NOT_UNDONE)                                              \
    X(PD_OUT, "pd-out", SYSTEM, NOT_UNDONE)                                            \
    X(POWER_SAVING, "power-saving", SYSTEM, NOT_UNDONE)                                \
    X(RESET, "reset", SYSTEM, COPIED)                                                  \
    X(REST_REMINDER, "rest-reminder", SYSTEM, COPIED | NOT_UNDONE | MAX_IS_NOISE)      \
    X(KVM, "kvm", SYSTEM, NOT_UNDONE)                                                  \
    X(MUTE, "mute", SYSTEM, NOT_UNDONE)                                                \
    X(POWER_INDICATOR, "power-indicator", SYSTEM, NOT_UNDONE)                          \
    X(POWER_KEY_LOCK, "power-key-lock", SYSTEM, NOT_UNDONE)                            \
    X(KEY_LOCK, "key-lock", SYSTEM, NOT_UNDONE)                                        \
    X(AUTO_INPUT, "auto-input", SYSTEM, NOT_UNDONE)                                    \
    X(PIP_LAYOUT, "pip-mode", PIP, NOT_UNDONE)                                         \
    X(PIP_SOURCE_A, "pip-source-a", PIP, NOT_UNDONE)                                   \
    X(PIP_SOURCE_B, "pip-source-b", PIP, NOT_UNDONE)                                   \
    X(PIP_MODE_A, "pip-mode-a", PIP, NOT_UNDONE)                                       \
    X(PIP_MODE_B, "pip-mode-b", PIP, NOT_UNDONE)                                       \
    X(OSD_KEYS, "osd", OSD, 0)                                                         \
    X(OSD_SHORTCUT_1, "osd-shortcut-1", OSD, NOT_UNDONE)                               \
    X(OSD_SHORTCUT_2, "osd-shortcut-2", OSD, NOT_UNDONE)                               \
    X(OSD_TIMEOUT, "osd-timeout", OSD, NOT_UNDONE)                                     \
    X(OSD_TRANSPARENCY, "osd-transparency", OSD, NOT_UNDONE)                           \
    X(USAGE_TIME, "usage-hours", INFO, 0)                                              \
    X(MCU_FIRMWARE, "mcu-firmware", INFO, 0)                                           \
    X(TABLE_VERSION, "vcp-version", INFO, 0)                                           \
    X(FIRMWARE, "firmware", INFO, 0)

typedef enum {
#define X(id, key, group, traits) SETTING_##id,
    SETTINGS(X)
#undef X
        SETTING_COUNT,
    SETTING_NONE = SETTING_COUNT,
} SettingId;

const char *setting_key(SettingId id);
// Whatever the case. SETTING_NONE when there is no such setting.
SettingId setting_by_key(const char *key);
Group setting_group(SettingId id);
const char *group_name(Group group);
bool setting_is(SettingId id, u8 trait);

// ---- a setting on one kind of monitor

typedef enum { SLIDER, CHOICE, SWITCH, ACTION, INFO } SettingKind;

// The texts are inside, not pointed to: 400 pairs of pointers would take more room than they do.
typedef struct {
    u16 value;
    char name[20], label[26];
} Choice;

enum {
    // Other settings use the rest of the same code, so a write must keep their bits.
    SHARES_CODE = 1 << 0,
    // Disruptive: the note says what happens, and it takes an explicit go-ahead.
    ASKS_FIRST = 1 << 1,
    NOT_ON_OLED = 1 << 2,
};

typedef struct {
    SettingId id;
    SettingKind kind;
    u8 code, flags;
    // The bits of the code that are this setting's. Its value is always those, shifted down: 0 or 1
    // for a switch, wherever its bit is.
    u16 mask;
    // The models it is for: the bits of model.h.
    u16 models;
    const char *label, *note;
    const Choice *choices;
    u8 choice_count;
    // The monitor must list one of these values for the code, or must list none. Up to the first 0.
    u16 need[4], avoid[4];
    // On some layouts a setting has another place in lists: right after this one. 0 for its own.
    SettingId listed_after;
} Setting;

const char *kind_name(SettingKind kind);
// A slider, choice or switch that may be changed without asking.
bool setting_is_changeable(const Setting *s);

static inline int setting_shift(const Setting *s) {
    return __builtin_ctz(s->mask);
}
// This setting's value in what the monitor sent for the whole code, and the other way round.
static inline u16 setting_value(const Setting *s, u16 raw) {
    return (u16)((raw & s->mask) >> setting_shift(s));
}
static inline u16 setting_raw(const Setting *s, u16 value) {
    return (u16)(value << setting_shift(s) & s->mask);
}

// Lists show the settings of a monitor by this number, from the lowest up.
static inline int setting_place(const Setting *s) {
    return s->listed_after ? 2 * (int)s->listed_after + 1 : 2 * (int)s->id;
}

// NULL when the value is none of the known ones.
const Choice *choice_with_value(const Setting *s, u16 value);
const Choice *choice_named(const Setting *s, const char *name);
