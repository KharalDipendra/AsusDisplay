#include "program_list.h"
#include "base/text.h"
#include <string.h>

// ---- names

// Hash table of strings (FNV-1a, open addressing), so listing hundreds of processes does not
// compare each with every other.
static const char **name_slot(NameSet *s, const char *name) {
    u32 hash = 2166136261u;
    for (const char *c = name; *c; c++)
        hash = (hash ^ (u8)*c) * 16777619u;
    size_t i = hash & (s->cap - 1);
    while (s->slots[i] && strcmp(s->slots[i], name))
        i = (i + 1) & (s->cap - 1);
    return &s->slots[i];
}
static void grow(NameSet *s) {
    NameSet bigger = {.names = s->names, .cap = MAX(s->cap * 2, (size_t)1024)};
    bigger.slots = NEW_ARRAY(s->names.arena, const char *, bigger.cap);
    for (size_t i = 0; i < s->names.len; i++)
        *name_slot(&bigger, s->names.at[i]) = s->names.at[i];
    *s = bigger;
}
bool name_set_add(NameSet *s, const char *name) {
    if (!*name) return false;
    if (s->names.len * 2 >= s->cap) grow(s);
    const char **slot = name_slot(s, name);
    if (*slot) return false;
    *slot = name;
    list_push(&s->names, name);
    return true;
}

// ---- installed programs

AppList app_list_new(Arena *a) {
    return (AppList){.seen = {.names = {.arena = a}}};
}

void app_list_add(AppList *l, const char *name, const char *process) {
    Arena *a = l->seen.names.arena;
    char *key = str_lower(a, str_trim(a, process));
    if (!name_set_add(&l->seen, key)) return;
    if (l->count == l->cap) {
        l->cap = MAX(l->cap * 2, (size_t)256);
        InstalledApp *bigger = NEW_ARRAY(a, InstalledApp, l->cap);
        if (l->count) memcpy(bigger, l->at, l->count * sizeof *bigger);
        l->at = bigger;
    }
    l->at[l->count++] = (InstalledApp){name, key};
}
