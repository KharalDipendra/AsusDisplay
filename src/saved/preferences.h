// The app's own preferences, kept in settings.json. The names and values in the file are those of version 1.2.x.
#pragma once
#include "app/words.h"
#include "ui/theme.h"

typedef struct {
    bool sync_brightness;        // move the brightness of all monitors together
    bool mode_sync;              // copy picture changes to other monitors of the same model
    bool auto_rotate;
    double sleep_multiplier;     // stretches the pauses between DDC/CI messages
    bool hotkeys_enabled;
    u16 idle_dim_minutes;        // 0 = off
    u16 idle_dim_level;
    bool target_mode;            // darken everything but the active window on OLED monitors
    Theme theme;
    TextRendering text_rendering;
    Language language;
    bool sync_osd_language;
    u64 appsync_poll_ms;
    bool auto_check_updates;
} Settings;

enum { APPSYNC_POLL_MIN_MS = 500, APPSYNC_POLL_MAX_MS = 60000 };

Settings settings_defaults(void);
Settings settings_load(void);                               // the defaults when the file is missing or damaged
bool settings_save(const Settings *s, Err *err);
