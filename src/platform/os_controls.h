// Display settings that belong to the operating system: HDR, rotation, light and dark theme, taskbar.
#pragma once
#include "../base/json.h"

typedef struct { i32 x, y, w, h; } ScreenRect;
typedef struct {
    const char *id, *name;
    ScreenRect bounds, work_area;
    u32 width, height, refresh_hz;
    u16 orientation;             // degrees
    bool hdr_supported, hdr_enabled, primary;
} OsDisplay;
typedef struct { bool system_light, app_light; } OsThemes;

OsDisplay *os_displays(Arena *a, size_t *count);
Json *os_display_json(Arena *a, const OsDisplay *d);
bool os_set_hdr(const char *id, bool on, Err *err);
bool os_rotate(const char *id, const char *connector, u16 degrees, Err *err);
bool os_taskbar_autohide(bool *on, Err *err);
bool os_set_taskbar_autohide(bool on, Err *err);
OsThemes os_themes(void);
bool os_set_system_theme(bool light, Err *err);
bool os_set_app_theme(bool light, Err *err);
char *os_monitor_under_cursor(Arena *a);                     // display id, or NULL
int orientation_degrees(u16 vcp_value);                      // VCP 0xAA to degrees, -1 if unknown
