// A growing list of strings.
//
//   StrList names = {.arena = a};
//   list_push(&names, "DP-1");
#pragma once
#include "arena.h"

typedef struct {
    Arena *arena;
    const char **at;
    size_t len, cap;
} StrList;

// Keeps the pointer, not a copy.
void list_push(StrList *l, const char *s);
bool list_has(const StrList *l, const char *s);
// By the value of the bytes.
void list_sort(StrList *l);
char *list_join(Arena *a, const StrList *l, const char *separator);
// The pieces between separators. There is always at least one, which may be empty.
StrList str_split(Arena *a, const char *s, char separator);
