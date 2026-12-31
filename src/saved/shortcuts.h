// The 21 global keyboard shortcuts and their settings. Registering them with the system is the
// app's job.
#pragma once
#include "base/json.h"

typedef enum {
    HK_EZ_OSD_TOGGLE,
    HK_BRIGHTNESS_UP,
    HK_BRIGHTNESS_DOWN,
    HK_TOGGLE_CROSSHAIR,
    HK_CYCLE_FPS_COUNTER,
    HK_CYCLE_INPUT,
    HK_CONTRAST_UP,
    HK_CONTRAST_DOWN,
    HK_SATURATION_UP,
    HK_SATURATION_DOWN,
    HK_OVERDRIVE_UP,
    HK_OVERDRIVE_DOWN,
    HK_BLUE_LIGHT_UP,
    HK_BLUE_LIGHT_DOWN,
    HK_SHADOW_BOOST_UP,
    HK_SHADOW_BOOST_DOWN,
    HK_TOGGLE_ASCR,
    HK_TOGGLE_PIP_PBP,
    HK_TOGGLE_KVM,
    HK_SWITCH_KVM_USB,
    HK_TOGGLE_POWER_SAVING,
    HK_COUNT
} HotkeyAction;
typedef struct {
    bool ctrl, alt, shift;
    char key[16];
} KeyCombo;
typedef struct {
    HotkeyAction action;
    bool enabled;
    KeyCombo combo;
} HotkeyBinding;
typedef struct {
    bool enabled, target_under_cursor, ez_osd_nav, gamepad_osd;
    HotkeyBinding bindings[HK_COUNT];
} Hotkeys; // file order

const char *hotkey_label(HotkeyAction a);
const char *hotkey_id(HotkeyAction a); // "ez-osd-toggle"
void key_normalize(const char *key, char out[16]);
void combo_label(const KeyCombo *c, char out[48]);
bool combo_valid(const KeyCombo *c);
Hotkeys hotkeys_defaults(void);
Hotkeys hotkeys_load(bool fallback_enabled);
bool hotkeys_save(const Hotkeys *h, Err *err);
int hotkeys_conflict(const Hotkeys *h, HotkeyAction a,
                     const KeyCombo *c); // the action that already has it, or -1
