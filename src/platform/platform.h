#pragma once
#include "../base/json.h"
char *config_dir(Arena *a);
bool write_json(const char *path, const Json *j, Err *err);
