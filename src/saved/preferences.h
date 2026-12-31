// The app's own preferences, kept in settings.json. The names and values in the file are those of
// version 1.2.x.
#pragma once
#include "base/error.h"
#include "appearance.h"
#include "language.h"

typedef struct {
    // Move the brightness of all monitors together.
    bool sync_brightness;
    // Copy changes of the picture to other monitors of the same model.
    bool mode_sync;
    bool auto_rotate;
    // Stretches the pauses between DDC/CI messages.
    double sleep_multiplier;
    bool shortcuts_enabled;
    // 0 is off.
    u16 idle_dim_minutes;
    u16 idle_dim_level;
    // Darken everything but the window in use on OLED monitors.
    bool target_mode;
    Theme theme;
    TextRendering text_rendering;
    Language language;
    // Give the monitors' own menus the language of the app.
    bool sync_osd_language;
    // How often to look which programs run.
    u32 program_poll_ms;
    bool auto_check_updates;
} Preferences;

enum { PROGRAM_POLL_MIN_MS = 500, PROGRAM_POLL_MAX_MS = 60000 };

Preferences preferences_defaults(void);
// The defaults when the file is missing or damaged.
Preferences preferences_load(void);
bool preferences_save(const Preferences *p, Err *err);
// They would be saved as the same file.
bool preferences_are_same(const Preferences *a, const Preferences *b);
