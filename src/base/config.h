// The folder where settings are, and reading and writing the JSON files in it.
#pragma once
#include "arena.h"
#include "error.h"
#include "json.h"

// The folder of this program, created if it is missing.
char *config_dir(Arena *a);
char *config_path(Arena *a, const char *file);

// `file` is a name in that folder. NULL when it is missing or damaged.
Json *load_json(Arena *a, const char *file);
bool save_json(const char *file, const Json *value, Err *err);

// To any path, laid out to be read by people. Creates the folder if it is missing.
bool write_json(const char *path, const Json *value, Err *err);
