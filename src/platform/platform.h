// Where settings live and how they are read and written, plus small helpers for one system.
#pragma once
#include "../base/json.h"

char *config_dir(Arena *a);                                  // created if missing
char *config_path(Arena *a, const char *file);
Json *load_json(Arena *a, const char *file);                 // from the config folder; NULL if missing or damaged
bool save_json(const char *file, const Json *value, Err *err);
bool write_json(const char *path, const Json *value, Err *err);  // pretty-printed; makes the folder
bool utf8_valid(const Bytes *text);                          // well-formed UTF-8 with no NUL in it
char *run_command(Arena *a, const char *const *argv);        // trimmed stdout, or NULL unless it exits 0 within 15 s
