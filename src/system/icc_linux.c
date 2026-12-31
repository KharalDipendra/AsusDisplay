#include "icc.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/process.h"

StrList icc_directories(Arena *a) {
    StrList dirs = {.arena = a};
    const char *home = env_get(a, "HOME");
    if (home) list_push(&dirs, path_join(a, home, ".local/share/icc"));
    list_push(&dirs, "/usr/share/color/icc");
    return dirs;
}

static bool copy_file(Arena *a, const char *source, const char *dest, Err *err) {
    Bytes profile;
    if (!read_bytes(a, source, &profile, err)) return fail_context(err, "%s", source);
    return write_bytes(dest, profile.ptr, profile.len, err) || fail_context(err, "%s", dest);
}

char *icc_install_file(Arena *a, const char *source, Err *err) {
    const char *dir = icc_directories(a).at[0];
    char *dest = path_join(a, dir, path_name(source));
    if (!make_dirs(dir, err) || !copy_file(a, source, dest, err)) return NULL;
    // Tells the colour manager about it, where there is one.
    run_command(a, (const char *[]){"colormgr", "import-profile", dest, NULL});
    return dest;
}
