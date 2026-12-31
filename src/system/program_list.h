// The lists that programs.c and the two systems' halves of it build up, without repeats.
#pragma once
#include "programs.h"
#include "base/str_list.h"

// Distinct names in the order they were added. Starts out as {.names = {.arena = a}}.
typedef struct {
    StrList names;
    const char **slots;
    size_t cap;
} NameSet;
// False when it was there already, or is empty.
bool name_set_add(NameSet *s, const char *name);

typedef struct {
    NameSet seen;
    InstalledApp *at;
    size_t count, cap;
} AppList;
AppList app_list_new(Arena *a);
// Skips a program that is there already.
void app_list_add(AppList *l, const char *name, const char *process);

// ---- one version per system

// Adds what the menu offers: .desktop files, or the shortcuts in the Start menu.
void find_menu_entries(AppList *l);
