#include "programs.h"
#include "program_list.h"
#include "base/text.h"
#include <stdlib.h>
#include <string.h>

char *exe_basename(Arena *a, const char *command) {
    char *text = str_trim(a, command);
    const char *name = text;
    for (const char *c = text; *c; c++)
        if (*c == '/' || *c == '\\') name = c + 1; // either system's paths, because of Wine
    char *lower = str_lower(a, str_trim(a, name));
    return *lower ? lower : NULL;
}

// ---- installed programs

static int by_name(const void *a, const void *b) {
    const InstalledApp *x = a, *y = b;
    int order = str_cmpi(x->name, y->name);
    if (!order) order = strcmp(x->name, y->name);
    return order ? order : strcmp(x->process, y->process);
}

InstalledApp *installed_apps(Arena *a, size_t *count) {
    AppList apps = app_list_new(a);
    find_menu_entries(&apps);
    StrList running = running_apps(a).processes;
    for (size_t i = 0; i < running.len; i++) {
        const char *process = running.at[i];
        size_t len = strlen(process);
        if (str_ends(process, ".exe")) len -= strlen(".exe");
        if (len < 2) continue;
        const char *name = str_dupn(a, process, len);
        app_list_add(&apps, name, name);
    }
    if (apps.count) qsort(apps.at, apps.count, sizeof *apps.at, by_name);
    *count = apps.count;
    return apps.at;
}
