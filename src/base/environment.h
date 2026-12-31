// What the system tells the program about where it runs.
#pragma once
#include "arena.h"

// NULL when unset or empty.
const char *env_get(Arena *a, const char *name);
// What main() got, but in UTF-8 on Windows too.
const char *const *program_arguments(Arena *a, int *count, char **argv);
// The full path of the running program, or NULL.
char *exe_path(Arena *a);
char *temp_dir(Arena *a);
// The folder in which each program has one for its settings.
char *config_home(Arena *a);
