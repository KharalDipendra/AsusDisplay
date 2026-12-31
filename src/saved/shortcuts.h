// The keyboard shortcuts that work everywhere: which there are and which keys they have.
// Registering them with the system is the app's job, and carrying them out the service's.
#pragma once
#include "base/error.h"

typedef enum {
    SHORTCUT_MENU_REMOTE,
    SHORTCUT_BRIGHTNESS_UP,
    SHORTCUT_BRIGHTNESS_DOWN,
    SHORTCUT_CROSSHAIR,
    SHORTCUT_FPS_COUNTER,
    SHORTCUT_NEXT_INPUT,
    SHORTCUT_CONTRAST_UP,
    SHORTCUT_CONTRAST_DOWN,
    SHORTCUT_SATURATION_UP,
    SHORTCUT_SATURATION_DOWN,
    SHORTCUT_OVERDRIVE_UP,
    SHORTCUT_OVERDRIVE_DOWN,
    SHORTCUT_BLUE_LIGHT_UP,
    SHORTCUT_BLUE_LIGHT_DOWN,
    SHORTCUT_SHADOW_BOOST_UP,
    SHORTCUT_SHADOW_BOOST_DOWN,
    SHORTCUT_ASCR,
    SHORTCUT_PIP,
    SHORTCUT_KVM,
    SHORTCUT_KVM_USB,
    SHORTCUT_POWER_SAVING,
    SHORTCUT_COUNT
} ShortcutId;

typedef struct {
    bool ctrl, alt, shift;
    char key[16];
} KeyCombo;
typedef struct {
    ShortcutId id;
    bool enabled;
    KeyCombo keys;
} Shortcut;
typedef struct {
    bool enabled;
    // Work on the monitor under the mouse, not on the one that is shown.
    bool under_mouse;
    // Ctrl with the arrows, Enter and Backspace works the monitor's own menu while that is open.
    bool menu_keys;
    // A gamepad works it too.
    bool menu_gamepad;
    // In the order of the file.
    Shortcut at[SHORTCUT_COUNT];
} Shortcuts;

const char *shortcut_label(ShortcutId id);
// As in the file: "ez-osd-toggle".
const char *shortcut_name(ShortcutId id);

Shortcuts shortcuts_defaults(void);
// `enabled` counts when the file is missing or damaged.
Shortcuts shortcuts_load(bool enabled);
bool shortcuts_save(const Shortcuts *s, Err *err);
// The shortcut other than `id` that has these keys already; SHORTCUT_COUNT for none.
ShortcutId shortcuts_conflict(const Shortcuts *s, ShortcutId id, const KeyCombo *keys);

void key_normalize(const char *key, char out[16]);
// "Ctrl+Alt+F1"
void key_combo_label(const KeyCombo *keys, char out[48]);
