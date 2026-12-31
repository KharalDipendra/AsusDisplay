#include "base/environment.h"
#include "base/file.h"
#include "staging.h"
#include <errno.h>
#include <ftw.h>
#include <stdio.h>
#include <sys/stat.h>

FolderResult stage_make_folder(const char *path, Err *err) {
    if (mkdir(path, 0700) == 0) return FOLDER_MADE;
    if (errno == EEXIST) return FOLDER_EXISTS;
    fail_system(err, NULL, errno);
    return FOLDER_FAILED;
}

static bool make_private_folders(char *path, Err *err) {
    for (char *c = path + 1; *c; c++) {
        if (*c != '/') continue;
        *c = 0;
        mkdir(path, 0700);
        *c = '/';
    }
    if (mkdir(path, 0700) == 0 || (errno == EEXIST && path_is_dir(path))) return true;
    return fail_system(err, NULL, errno);
}

char *stage_parent(Arena *a, Err *err) {
    const char *runtime = env_get(a, "XDG_RUNTIME_DIR");
    const char *home = env_get(a, "HOME");
    if (!runtime && !home) {
        fail(err, "cannot determine private staging directory (XDG_RUNTIME_DIR/HOME unset)");
        return NULL;
    }
    char *parent = runtime ? path_join(a, runtime, "asusdisplay")
                           : path_join(a, home, ".cache/asusdisplay");
    if (!make_private_folders(parent, err)) {
        fail_context(err, "cannot create %s", parent);
        return NULL;
    }
    chmod(parent, 0700);
    return parent;
}

static int remove_entry(const char *path, UNUSED const struct stat *st, UNUSED int type,
                        UNUSED struct FTW *at) {
    return remove(path);
}
void stage_remove(const char *folder) {
    enum { OPEN_FOLDERS = 16 };
    // Never follows a link out of the folder.
    nftw(folder, remove_entry, OPEN_FOLDERS, FTW_DEPTH | FTW_PHYS);
}
