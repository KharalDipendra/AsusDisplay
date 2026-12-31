// Windows half of appsync.h: the process list, the foreground window and the Start menu.
#include "programs.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include "base/utf16.h"
#include <windows.h>
#include <string.h>
#include <tlhelp32.h>

// ---- running programs

// The GDI name of the monitor a window is on, "\\.\DISPLAY1", which is also how monitor ids start
// on Windows.
static const char *monitor_of_window(Arena *a, HWND window) {
    HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW info = {.cbSize = sizeof info};
    if (!monitor || !GetMonitorInfoW(monitor, (MONITORINFO *)&info) || !*info.szDevice) return NULL;
    return utf8_from16(a, info.szDevice);
}

RunningApps running_apps(Arena *a) {
    RunningApps apps = {.processes = {.arena = a}};
    HWND window = GetForegroundWindow();
    DWORD foreground = 0;
    if (window) {
        GetWindowThreadProcessId(window, &foreground);
        apps.monitor = monitor_of_window(a, window);
    }
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return apps;

    StrList others = {.arena = a};
    PROCESSENTRY32W process = {.dwSize = sizeof process};
    for (BOOL more = Process32FirstW(snapshot, &process); more;
         more = Process32NextW(snapshot, &process)) {
        const char *name = str_lower(a, utf8_from16(a, process.szExeFile));
        if (foreground && process.th32ProcessID == foreground)
            apps.foreground = name;
        else
            list_push(&others, name);
    }
    CloseHandle(snapshot);

    NameSet set = {.names = {.arena = a}};
    if (apps.foreground) name_set_add(&set, apps.foreground);
    for (size_t i = 0; i < others.len; i++)
        name_set_add(&set, others.at[i]);
    apps.processes = set.names;
    return apps;
}

// ---- Start menu

enum { MAX_DEPTH = 8 };

static void find_shortcuts(AppList *l, const char *dir, int depth) {
    Arena *a = l->seen.names.arena;
    StrList names = list_dir(a, dir);
    for (size_t i = 0; i < names.len; i++) {
        const char *path = path_join(a, dir, names.at[i]);
        if (path_is_dir(path)) {
            if (depth < MAX_DEPTH) find_shortcuts(l, path, depth + 1);
        } else if (str_endsi(names.at[i], ".lnk") && strlen(names.at[i]) > 4) {
            const char *name = str_dupn(a, names.at[i], strlen(names.at[i]) - 4);
            app_list_add(l, name, name);
        }
    }
}

void find_menu_entries(AppList *l) {
    static const char *const ROOTS[] = {"ProgramData", "APPDATA"};
    Arena *a = l->seen.names.arena;
    for (size_t i = 0; i < COUNT(ROOTS); i++) {
        const char *root = env_get(a, ROOTS[i]);
        if (root)
            find_shortcuts(l, path_join(a, root, "Microsoft\\Windows\\Start Menu\\Programs"), 0);
    }
}
