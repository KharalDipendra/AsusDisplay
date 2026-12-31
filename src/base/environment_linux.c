#include "environment.h"
#include "file.h"
#include "text.h"
#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

const char *env_get(Arena *a, const char *name) {
    const char *value = getenv(name);
    return str_empty(value) ? NULL : str_dup(a, value);
}

const char *const *program_arguments(Arena *a UNUSED, int *count UNUSED, char **argv) {
    return (const char *const *)argv;
}

char *exe_path(Arena *a) {
    char path[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", path, sizeof path);
    // With no room left, the path may have been cut.
    return n > 0 && (size_t)n < sizeof path ? str_dupn(a, path, (size_t)n) : NULL;
}

char *temp_dir(Arena *a) {
    const char *chosen = env_get(a, "TMPDIR");
    return str_dup(a, chosen ? chosen : "/tmp");
}

char *config_home(Arena *a) {
    const char *chosen = env_get(a, "XDG_CONFIG_HOME");
    if (chosen) return str_dup(a, chosen);
    const char *home = env_get(a, "HOME");
    return home ? path_join(a, home, ".config") : str_dup(a, "/tmp");
}
