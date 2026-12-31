#include "icc.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include "base/utf16.h"
#include <windows.h>
#include <icm.h>

StrList icc_directories(Arena *a) {
    StrList dirs = {.arena = a};
    const char *root = env_get(a, "SystemRoot");
    list_push(&dirs, path_join(a, root ? root : "C:\\Windows", "System32\\spool\\drivers\\color"));
    return dirs;
}

char *icc_install_file(Arena *a, const char *source, Err *err) {
    if (!InstallColorProfileW(NULL, utf16(a, source))) {
        fail_system(err, "InstallColorProfileW failed", (int)GetLastError());
        return NULL;
    }
    char *target = path_join(a, icc_directories(a).at[0], path_name(source));
    return path_exists(target) ? target : str_dup(a, source);
}
