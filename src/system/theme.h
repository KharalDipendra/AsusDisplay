// The look of the desktop: light or dark, and whether the taskbar hides. theme_linux.c asks GNOME
// or KDE, theme_windows.c uses the registry and the shell.
#pragma once
#include "base/error.h"

// Linux has one theme for both.
typedef struct {
    bool system_light, app_light;
} OsThemes;
// Light when the system does not tell.
OsThemes os_themes(void);
bool os_set_system_theme(bool light, Err *err);
bool os_set_app_theme(bool light, Err *err);

// Always an error on Linux.
bool os_taskbar_autohide(bool *on, Err *err);
bool os_set_taskbar_autohide(bool on, Err *err);
