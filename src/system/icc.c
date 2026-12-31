#include "icc.h"
#include "base/file.h"
#include "base/text.h"
#include <string.h>

static bool is_profile_name(const char *name) {
    return (str_endsi(name, ".icc") || str_endsi(name, ".icm")) && strlen(name) > strlen(".icc");
}

StrList icc_list(Arena *a) {
    StrList found = {.arena = a}, dirs = icc_directories(a);
    for (size_t d = 0; d < dirs.len; d++) {
        StrList names = list_dir(a, dirs.at[d]);
        for (size_t i = 0; i < names.len; i++) {
            char *path = path_join(a, dirs.at[d], names.at[i]);
            if (is_profile_name(names.at[i]) && path_is_file(path)) list_push(&found, path);
        }
    }
    list_sort(&found);
    return found;
}

char *icc_install(Arena *a, const char *source, Err *err) {
    if (path_is_file(source)) return icc_install_file(a, source, err);
    fail(err, "ICC profile not found: %s", source);
    return NULL;
}
