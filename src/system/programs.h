// What appsync.c needs from each system: appsync_linux.c and appsync_windows.c.
#pragma once
#include "base/str_list.h"
#include "saved/program_rules.h"

// Distinct names in the order they were added. Zero-initialise with an arena: NameSet s = {.names =
// {.arena = a}};
typedef struct {
    StrList names;
    const char **slots;
    size_t cap;
} NameSet;
bool name_set_add(NameSet *s, const char *name); // false when it was there already, or is empty

typedef struct {
    NameSet seen;
    InstalledApp *at;
    size_t count, cap;
} AppList;
void app_list_add(AppList *l, const char *name,
                  const char *process); // skips a program that is there already

void find_menu_entries(AppList *l); // .desktop files, or the shortcuts in the Start menu
