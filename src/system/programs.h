// The programs on this computer: which are running, which one is in front, and which are installed.
#pragma once
#include "base/str_list.h"

// All names are in lower case. `foreground` is the program in front, and `monitor` where its window
// is, as "\\.\DISPLAY1". Both are NULL when unknown; Linux never tells the monitor.
typedef struct {
    const char *foreground, *monitor;
    StrList processes;
} RunningApps;
RunningApps running_apps(Arena *a);

typedef struct {
    const char *name, *process;
} InstalledApp;
// Those in the menu and those running, sorted by name.
InstalledApp *installed_apps(Arena *a, size_t *count);

// "firefox" for "/usr/bin/Firefox " or "C:\Apps\Firefox"; NULL if nothing is left.
char *exe_basename(Arena *a, const char *command);
