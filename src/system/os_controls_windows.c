#include "os_controls.h"
#include "win_display.h"
#include "base/text.h"
#include "base/utf16.h"
#include <shellapi.h>
#include <string.h>

// ---- HDR

typedef struct {
    bool supported, enabled;
} HdrState;

static HdrState hdr_state(const DisplayPath *display) {
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO info = {
        .header =
            {
                .type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO,
                .size = sizeof info,
                .adapterId = display->path.targetInfo.adapterId,
                .id = display->path.targetInfo.id,
            },
    };
    if (DisplayConfigGetDeviceInfo(&info.header) != ERROR_SUCCESS) return (HdrState){0};
    return (HdrState){info.advancedColorSupported, info.advancedColorEnabled};
}
static const DisplayPath *path_named(const DisplayPath *paths, size_t count, const char *gdi_name) {
    const DisplayPath *found = NULL;
    for (size_t i = 0; i < count; i++)
        if (str_eq(paths[i].gdi_name, gdi_name)) found = &paths[i];
    return found;
}
// Two physical monitors that mirror one output are told apart by "#0", "#1" after the GDI name.
static char *without_suffix(Arena *a, const char *id) {
    return str_dupn(a, id, strcspn(id, "#"));
}

static bool set_hdr(Arena *a, const char *id, bool on, Err *err) {
    size_t count;
    DisplayPath *paths = display_paths(a, &count);
    const DisplayPath *display = path_named(paths, count, without_suffix(a, id));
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

// ---- display list and rotation

static ScreenRect to_rect(RECT r) {
    return (ScreenRect){r.left, r.top, r.right - r.left, r.bottom - r.top};
}

OsDisplay *os_displays(Arena *a, size_t *count) {
    size_t monitor_count, path_count;
    HMONITOR *monitors = display_monitors(a, &monitor_count);
    DisplayPath *paths = display_paths(a, &path_count);
    OsDisplay *list = NEW_ARRAY(a, OsDisplay, monitor_count);
    *count = 0;
    for (size_t i = 0; i < monitor_count; i++) {
        MONITORINFOEXW info;
        if (!display_info(monitors[i], &info)) continue;
        DEVMODEW mode = {.dmSize = sizeof mode};
        EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode);
        const char *id = utf8_from16(a, info.szDevice);
        const DisplayPath *path = path_named(paths, path_count, id);
        HdrState hdr = path ? hdr_state(path) : (HdrState){0};
        list[(*count)++] = (OsDisplay){
            .id = id,
            .name = id,
            .bounds = to_rect(info.rcMonitor),
            .work_area = to_rect(info.rcWork),
            .width = mode.dmPelsWidth,
            .height = mode.dmPelsHeight,
            .refresh_hz = mode.dmDisplayFrequency,
            .orientation =
                mode.dmDisplayOrientation <= DMDO_270 ? (u16)(mode.dmDisplayOrientation * 90) : 0,
            .hdr_supported = hdr.supported,
            .hdr_enabled = hdr.enabled,
            .primary = info.dwFlags & MONITORINFOF_PRIMARY,
        };
    }
    return list;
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

char *os_monitor_under_cursor(Arena *a) {
    POINT cursor;
    MONITORINFOEXW info;
    if (!GetCursorPos(&cursor)) return NULL;
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    return monitor && display_info(monitor, &info) ? utf8_from16(a, info.szDevice) : NULL;
}

// ---- taskbar

bool os_taskbar_autohide(bool *on, UNUSED Err *err) {
    APPBARDATA bar = {.cbSize = sizeof bar};
    *on = SHAppBarMessage(ABM_GETSTATE, &bar) & ABS_AUTOHIDE;
    return true;
}
bool os_set_taskbar_autohide(bool on, UNUSED Err *err) {
    APPBARDATA bar = {.cbSize = sizeof bar, .lParam = on ? ABS_AUTOHIDE : 0};
    SHAppBarMessage(ABM_SETSTATE, &bar);
    return true;
}

// ---- light and dark theme

static const wchar_t PERSONALIZE[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";

static bool theme_is_light(const wchar_t *value) {
    DWORD light = 1, size = sizeof light;
    LSTATUS rc = RegGetValueW(HKEY_CURRENT_USER, PERSONALIZE, value, RRF_RT_REG_DWORD, NULL, &light,
                              &size);
    return rc != ERROR_SUCCESS || light;
}
static bool set_theme(const wchar_t *value, bool light, Err *err) {
    HKEY key;
    LSTATUS rc = RegOpenKeyExW(HKEY_CURRENT_USER, PERSONALIZE, 0, KEY_SET_VALUE, &key);
    if (rc != ERROR_SUCCESS) return fail(err, "RegOpenKeyExW failed (%ld)", rc);
    DWORD data = light;
    rc = RegSetValueExW(key, value, 0, REG_DWORD, (const BYTE *)&data, sizeof data);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS) return fail(err, "RegSetValueExW failed (%ld)", rc);
    // Running programs repaint only when told; one that hangs may not hold us up.
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet",
                        SMTO_ABORTIFHUNG, 500, NULL);
    return true;
}
OsThemes os_themes(void) {
    return (OsThemes){theme_is_light(L"SystemUsesLightTheme"),
                      theme_is_light(L"AppsUseLightTheme")};
}
bool os_set_system_theme(bool light, Err *err) {
    return set_theme(L"SystemUsesLightTheme", light, err);
}
bool os_set_app_theme(bool light, Err *err) {
    return set_theme(L"AppsUseLightTheme", light, err);
}
