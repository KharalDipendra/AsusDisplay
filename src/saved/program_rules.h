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

AppSync appsync_load(Arena *a);
bool appsync_save(const AppSync *c, Err *err);
const AppRule *appsync_match(const AppSync *c, const char *foreground,
                             const StrList *processes); // foreground may be NULL
