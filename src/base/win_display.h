// Lists of the attached displays, as Win32 gives them. Finding monitors, HDR and rotation all start
// from these.
#pragma once
#include "arena.h"
#include <windows.h>

// An active output: the GDI name its desktop area goes by ("\\.\DISPLAY1") and the path that names
// adapter and target.
typedef struct {
    const char *gdi_name;
    DISPLAYCONFIG_PATH_INFO path;
} DisplayPath;
DisplayPath *display_paths(Arena *a, size_t *count);

// In the order Windows enumerates them.
HMONITOR *display_monitors(Arena *a, size_t *count);
// The GDI name ends up in `szDevice`.
bool display_info(HMONITOR monitor, MONITORINFOEXW *out);
