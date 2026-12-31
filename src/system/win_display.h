// Win32 lists of the attached displays. Both the DDC transport and the HDR and rotation controls
// start from these.
#pragma once
#include "base/arena.h"
#include <windows.h>

// An active output: the GDI name its desktop area goes by ("\\.\DISPLAY1") and the path that names
// adapter and target.
typedef struct {
    const char *gdi_name;
    DISPLAYCONFIG_PATH_INFO path;
} DisplayPath;
DisplayPath *display_paths(Arena *a, size_t *count);

HMONITOR *display_monitors(Arena *a, size_t *count);      // in the order Windows enumerates them
bool display_info(HMONITOR monitor, MONITORINFOEXW *out); // out->szDevice is the GDI name
