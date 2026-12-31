// Running programs from the process list, installed ones from the Start menu.
#include "program_list.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include "base/utf16.h"
#include "base/win_display.h"
#include <windows.h>
#include <string.h>
#include <tlhelp32.h>

// ---- running programs

// "\\.\DISPLAY1", which is also how monitor ids start on Windows.
static const char *monitor_of_window(Arena *a, HWND window) {
    HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW info;
    if (!monitor || !display_info(monitor, &info) || !*info.szDevice) return NULL;
    return utf8_from16(a, info.szDevice);
}

// The names of all processes except the one in front, whose name goes into `foreground_name`.
static StrList other_processes(Arena *a, DWORD foreground, const char **foreground_name) {
    StrList others = {.arena = a};
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return others;
    PROCESSENTRY32W process = {.dwSize = sizeof process};
    for (BOOL more = Process32FirstW(snapshot, &process); more;
         more = Process32NextW(snapshot, &process)) {
        const char *name = str_lower(a, utf8_from16(a, process.szExeFile));
        if (foreground && process.th32ProcessID == foreground)
            *foreground_name = name;
        else
            list_push(&others, name);
    }
    CloseHandle(snapshot);
    return others;
}

RunningApps running_apps(Arena *a) {
    RunningApps apps = {0};
    HWND window = GetForegroundWindow();
    DWORD foreground = 0;
    if (window) {
        GetWindowThreadProcessId(window, &foreground);
        apps.monitor = monitor_of_window(a, window);
    }
    StrList others = other_processes(a, foreground, &apps.foreground);
    NameSet set = {.names = {.arena = a}};
    if (apps.foreground) name_set_add(&set, apps.foreground);
    for (size_t i = 0; i < others.len; i++)
        name_set_add(&set, others.at[i]);
    apps.processes = set.names;
    return apps;
}

// ---- Start menu

static const char ENDING[] = ".lnk";

static bool is_shortcut(const char *name) {
    return str_endsi(name, ENDING) && strlen(name) > strlen(ENDING);
}

static void find_shortcuts(AppList *l, const char *dir, int depth) {
    enum { MAX_DEPTH = 8 }; // a folder may link back to one above it
    Arena *a = l->seen.names.arena;
    StrList names = list_dir(a, dir);
    for (size_t i = 0; i < names.len; i++) {
        const char *path = path_join(a, dir, names.at[i]);
        if (path_is_dir(path)) {
            if (depth < MAX_DEPTH) find_shortcuts(l, path, depth + 1);
        } else if (is_shortcut(names.at[i])) {
            const char *name = str_dupn(a, names.at[i], strlen(names.at[i]) - strlen(ENDING));
            app_list_add(l, name, name);
        }
    }
}

void find_menu_entries(AppList *l) {
    static const char *const ROOTS[] = {"ProgramData", "APPDATA"};
    static const char MENU[] = "Microsoft\\Windows\\Start Menu\\Programs";
    Arena *a = l->seen.names.arena;
    for (size_t i = 0; i < COUNT(ROOTS); i++) {
        const char *root = env_get(a, ROOTS[i]);
        if (root) find_shortcuts(l, path_join(a, root, MENU), 0);
    }
}
