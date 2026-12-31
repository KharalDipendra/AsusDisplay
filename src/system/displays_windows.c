#include "displays.h"
#include "base/text.h"
#include "base/utf16.h"
#include "base/win_display.h"
#include <string.h>

// ---- the list

static ScreenRect to_rect(RECT r) {
    return (ScreenRect){r.left, r.top, r.right - r.left, r.bottom - r.top};
}

typedef struct {
    DisplayPath *at;
    size_t count;
} Paths;

// The last one wins when a cloned output has several. NULL if there is none.
static const DisplayPath *path_named(const Paths *paths, const char *gdi_name) {
    for (size_t i = paths->count; i--;)
        if (str_eq(paths->at[i].gdi_name, gdi_name)) return &paths->at[i];
    return NULL;
}

typedef struct {
    bool supported, enabled;
} HdrState;

// Nothing at all when `path` is NULL.
static HdrState hdr_state(const DisplayPath *path) {
    if (!path) return (HdrState){0};
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO info = {
        .header =
            {
                .type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO,
                .size = sizeof info,
                .adapterId = path->path.targetInfo.adapterId,
                .id = path->path.targetInfo.id,
            },
    };
    if (DisplayConfigGetDeviceInfo(&info.header) != ERROR_SUCCESS) return (HdrState){0};
    return (HdrState){info.advancedColorSupported, info.advancedColorEnabled};
}

static OsDisplay describe(Arena *a, const MONITORINFOEXW *info, const Paths *paths) {
    DEVMODEW mode = {.dmSize = sizeof mode};
    EnumDisplaySettingsW(info->szDevice, ENUM_CURRENT_SETTINGS, &mode);
    const char *id = utf8_from16(a, info->szDevice);
    HdrState hdr = hdr_state(path_named(paths, id));
    DWORD turn = mode.dmDisplayOrientation; // quarters: DMDO_DEFAULT to DMDO_270
    return (OsDisplay){
        .id = id,
        .name = id,
        .bounds = to_rect(info->rcMonitor),
        .work_area = to_rect(info->rcWork),
        .width = mode.dmPelsWidth,
        .height = mode.dmPelsHeight,
        .refresh_hz = mode.dmDisplayFrequency,
        .orientation = turn <= DMDO_270 ? (u16)(turn * 90) : 0,
        .hdr_supported = hdr.supported,
        .hdr_enabled = hdr.enabled,
        .primary = info->dwFlags & MONITORINFOF_PRIMARY,
    };
}

OsDisplay *os_displays(Arena *a, size_t *count) {
    size_t monitor_count;
    HMONITOR *monitors = display_monitors(a, &monitor_count);
    Paths paths;
    paths.at = display_paths(a, &paths.count);
    OsDisplay *list = NEW_ARRAY(a, OsDisplay, monitor_count);
    *count = 0;
    for (size_t i = 0; i < monitor_count; i++) {
        MONITORINFOEXW info;
        if (display_info(monitors[i], &info)) list[(*count)++] = describe(a, &info, &paths);
    }
    return list;
}

char *os_monitor_under_cursor(Arena *a) {
    POINT cursor;
    MONITORINFOEXW info;
    if (!GetCursorPos(&cursor)) return NULL;
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    return monitor && display_info(monitor, &info) ? utf8_from16(a, info.szDevice) : NULL;
}

// ---- HDR and rotation

// Two physical monitors that mirror one output are told apart by "#0", "#1" after the GDI name.
static char *without_suffix(Arena *a, const char *id) {
    return str_dupn(a, id, strcspn(id, "#"));
}

static bool set_hdr(Arena *a, const char *id, bool on, Err *err) {
    Paths paths;
    paths.at = display_paths(a, &paths.count);
    const DisplayPath *display = path_named(&paths, without_suffix(a, id));
    if (!display) return fail(err, "display path '%s' not found", id);
    if (!hdr_state(display).supported)
        return fail(err, "monitor or output does not support Windows HDR");
    DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE request = {
        .header =
            {
                .type = DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE,
                .size = sizeof request,
                .adapterId = display->path.targetInfo.adapterId,
                .id = display->path.targetInfo.id,
            },
        .enableAdvancedColor = on,
    };
    LONG rc = DisplayConfigSetDeviceInfo(&request.header);
    return rc == ERROR_SUCCESS || fail(err, "DisplayConfigSetDeviceInfo failed (%ld)", rc);
}
bool os_set_hdr(const char *id, bool on, Err *err) {
    Arena t = {0};
    bool ok = set_hdr(&t, id, on, err);
    arena_release(&t);
    return ok;
}

static bool rotate(Arena *a, const char *id, u16 degrees, Err *err) {
    char *name = without_suffix(a, id);
    const wchar_t *device = utf16(a, name);
    DEVMODEW mode = {.dmSize = sizeof mode};
    if (!EnumDisplaySettingsW(device, ENUM_CURRENT_SETTINGS, &mode))
        return fail(err, "EnumDisplaySettingsW failed for %s", name);
    DWORD turn = degrees / 90u; // DMDO_DEFAULT, DMDO_90, DMDO_180, DMDO_270
    if (mode.dmDisplayOrientation % 2 != turn % 2) {
        DWORD width = mode.dmPelsWidth;
        mode.dmPelsWidth = mode.dmPelsHeight;
        mode.dmPelsHeight = width;
    }
    mode.dmDisplayOrientation = turn;
    mode.dmFields |= DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
    LONG rc = ChangeDisplaySettingsExW(device, &mode, NULL, CDS_UPDATEREGISTRY, NULL);
    return rc == DISP_CHANGE_SUCCESSFUL || fail(err, "ChangeDisplaySettingsExW failed (%ld)", rc);
}
bool os_rotate(const char *id, UNUSED const char *connector, u16 degrees, Err *err) {
    degrees %= 360;
    if (degrees % 90) return fail(err, "unsupported orientation: %u", degrees);
    Arena t = {0};
    bool ok = rotate(&t, id, degrees, err);
    arena_release(&t);
    return ok;
}
