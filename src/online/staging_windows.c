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

static bool is_link(Arena *a, const char *path) {
    DWORD attributes = GetFileAttributesW(wide_path(a, path));
    return attributes != INVALID_FILE_ATTRIBUTES && attributes & FILE_ATTRIBUTE_REPARSE_POINT;
}
static void remove_tree(Arena *a, const char *folder) {
    // Never follows a link out of the folder. RemoveDirectoryW removes the link itself.
    if (!is_link(a, folder)) {
        StrList names = list_dir(a, folder);
        for (size_t i = 0; i < names.len; i++) {
            const char *entry = path_join(a, folder, names.at[i]);
            if (!remove_file(entry)) remove_tree(a, entry);
        }
    }
    RemoveDirectoryW(wide_path(a, folder));
}
void stage_remove(const char *folder) {
    Arena t = {0};
    remove_tree(&t, folder);
    arena_release(&t);
}
