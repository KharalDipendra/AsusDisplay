#include "environment.h"
#include "file.h"
#include "text.h"
#include "utf16.h"
#include <windows.h>
#include <shellapi.h>

const char *env_get(Arena *a, const char *name) {
    wchar_t *wide_name = utf16(a, name);
    DWORD room = GetEnvironmentVariableW(wide_name, NULL, 0);
    if (room <= 1) return NULL;
    wchar_t *value = NEW_ARRAY(a, wchar_t, room);
    return GetEnvironmentVariableW(wide_name, value, room) ? utf8_from16(a, value) : NULL;
}

// The arguments that C hands to main() have lost every character outside the system's code page, so
// the original command line is read again.
const char *const *program_arguments(Arena *a, int *count, char **argv UNUSED) {
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), count);
    if (!wide) *count = 0;
    const char **words = NEW_ARRAY(a, const char *, *count + 1);
    for (int i = 0; i < *count; i++)
        words[i] = utf8_from16(a, wide[i]);
    LocalFree(wide);
    return words;
}

char *exe_path(Arena *a) {
    wchar_t path[4096];
    DWORD n = GetModuleFileNameW(NULL, path, COUNT(path));
    // With no room left, the path has been cut.
    return n && n < COUNT(path) ? utf8_from16(a, path) : NULL;
}

char *temp_dir(Arena *a) {
    wchar_t path[MAX_PATH + 1];
    DWORD n = GetTempPathW(COUNT(path), path);
    if (!n) return str_dup(a, "C:\\Windows\\Temp");
    if (path[n - 1] == '\\') path[n - 1] = 0;
    return utf8_from16(a, path);
}

char *config_home(Arena *a) {
    const char *chosen = env_get(a, "APPDATA");
    if (chosen) return str_dup(a, chosen);
    const char *home = env_get(a, "USERPROFILE");
    return home ? path_join(a, home, ".config") : temp_dir(a);
}
