// Switches picture mode or profile when a given program is in use.
#pragma once
#include "base/json.h"
#include "base/str_list.h"

typedef struct {
    const char *id, *name, *process, *profile, *monitor;
    i32 mode;
    bool enabled;
} AppRule; // NULL and -1 = not set
typedef struct {
    bool enabled, only_when_on_monitor;
    u64 poll_ms;
    i32 default_mode;    // -1 = leave alone
    const char *monitor; // NULL = first
    AppRule *rules;
    size_t rule_count;
} AppSync;
typedef struct {
    const char *name, *process;
} InstalledApp;
// `monitor` is the one the foreground window is on: its connector on Linux, "\\.\DISPLAY1" on
// Windows. NULL when unknown.
typedef struct {
    const char *foreground, *monitor;
    StrList processes;
} RunningApps;

AppSync appsync_load(Arena *a);
bool appsync_save(const AppSync *c, Err *err);
char *exe_basename(Arena *a, const char *command); // NULL if empty
const AppRule *appsync_match(const AppSync *c, const char *foreground,
                             const StrList *processes); // foreground may be NULL
RunningApps running_apps(Arena *a);
InstalledApp *installed_apps(Arena *a, size_t *count);
bool desktop_entry_parse(Arena *a, const char *text, InstalledApp *out);
