#include "base/environment.h"
#include "base/file.h"
#include "base/utf16.h"
#include "staging.h"
#include <windows.h>

FolderResult stage_make_folder(const char *path, Err *err) {
    Arena t = {0};
    bool made = CreateDirectoryW(wide_path(&t, path), NULL);
    DWORD code = GetLastError();
    arena_release(&t);
    if (made) return FOLDER_MADE;
    if (code == ERROR_ALREADY_EXISTS) return FOLDER_EXISTS;
    fail_system(err, NULL, (int)code);
    return FOLDER_FAILED;
}

char *stage_parent(Arena *a, Err *err) {
    char *parent = path_join(a, temp_dir(a), "asusdisplay-upd");
    Err reason;
    if (make_dirs(parent, &reason)) return parent;
    fail(err, "cannot create %s", reason.msg);
    return NULL;
}

// Called before anything is unpacked, so there are only files in it.
void stage_remove(const char *folder) {
    Arena t = {0};
    StrList names = list_dir(&t, folder);
    for (size_t i = 0; i < names.len; i++)
        remove_file(path_join(&t, folder, names.at[i]));
    RemoveDirectoryW(wide_path(&t, folder));
    arena_release(&t);
}
