// What the system tells every program: light or dark, sleep, displays, shortcuts pressed, the end
// of the session.
#include "windows_desktop.h"

// ---- light or dark

static bool theme_is_dark(void) {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
    return !light;
}

void news_read_theme(void) {
    atomic_store(&desktop.news.dark, theme_is_dark());
}

bool desktop_prefers_dark(void) {
    return atomic_load(&desktop.news.dark);
}

static void theme_changed(void) {
    bool dark = theme_is_dark();
    if (atomic_exchange(&desktop.news.dark, dark) == dark) return;
    frame_follow_theme(&desktop.window);
    push_event((DesktopEvent){.kind = EV_THEME});
}

// Whether text has coloured edges can only be asked for, so this is not about news.
bool desktop_prefers_subpixel(void) {
    BOOL smooth = FALSE;
    UINT how = 0;
    SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &smooth, 0);
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0, &how, 0);
    return smooth && how == FE_FONTSMOOTHINGCLEARTYPE;
}

// ---- sleep and the end of the session

// The news that it is back can come twice.
static void power_changed(WPARAM what) {
    bool sleeps = what == PBT_APMSUSPEND;
    bool wakes = what == PBT_APMRESUMEAUTOMATIC || what == PBT_APMRESUMESUSPEND;
    if ((!sleeps && !wakes) || sleeps == desktop.news.asleep) return;
    desktop.news.asleep = sleeps;
    if (wakes) push_event((DesktopEvent){.kind = EV_RESUME});
}

// Windows ends the program as soon as this message has been answered, so the app gets time to save
// first.
static void session_ends(void) {
    enum { PATIENCE_MS = 4000 }; // after 5 seconds the system would offer to kill us
    push_event((DesktopEvent){.kind = EV_QUIT});
    wait_for_main_thread(desktop.window_thread.app_ended, PATIENCE_MS);
}

// ----------------------------------------------------------------

bool news_message(const MSG *m, LRESULT *answer) {
    switch (m->message) {
    case WM_HOTKEY:
        push_event((DesktopEvent){.kind = EV_SHORTCUT, .shortcut = (int)m->wParam});
        return true;
    case WM_DISPLAYCHANGE: push_event((DesktopEvent){.kind = EV_DISPLAYS}); return true;
    case WM_POWERBROADCAST:
        power_changed(m->wParam);
        *answer = TRUE;
        return true;
    case WM_ENDSESSION:
        if (m->wParam) session_ends();
        return true;
    case WM_SETTINGCHANGE: {
        const wchar_t *what = (const wchar_t *)m->lParam;
        if (what && !wcscmp(what, L"ImmersiveColorSet")) theme_changed();
        return true;
    }
    default: return false;
    }
}
