#include "theme.h"
#include <windows.h>
#include <shellapi.h>

// ---- light and dark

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
    enum { REPLY_LIMIT_MS = 500 };
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet",
                        SMTO_ABORTIFHUNG, REPLY_LIMIT_MS, NULL);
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
