// The screens as the operating system sees them: where they are on the desktop, HDR and rotation.
// displays_linux.c asks the desktop's own tools, displays_windows.c the display configuration API.
#pragma once
#include "base/json.h"

typedef struct {
    i32 x, y, w, h;
} ScreenRect;
typedef struct {
    // The connector ("DP-1") on Linux and the GDI name ("\\.\DISPLAY1") on Windows.
    const char *id, *name;
    ScreenRect bounds, work_area;
    u32 width, height, refresh_hz;
    u16 orientation; // degrees
    bool hdr_supported, hdr_enabled, primary;
} OsDisplay;

// NULL when the system does not tell.
OsDisplay *os_displays(Arena *a, size_t *count);
Json *os_display_json(Arena *a, const OsDisplay *display);
// The id of the display the mouse is on, or NULL.
char *os_monitor_under_cursor(Arena *a);
// Whether two ids are the same display. The case does not count, and neither does the "#1" that
// tells apart the monitors of a cloned desktop.
bool same_display(const char *a, const char *b);

// `id` is that of a monitor (Display), which may carry "#1" for a cloned desktop on Windows.
bool os_set_hdr(const char *id, bool on, Err *err);
// 0, 90, 180 or 270 degrees. Linux needs the connector's name, Windows the id.
bool os_rotate(const char *id, const char *connector, u16 degrees, Err *err);
