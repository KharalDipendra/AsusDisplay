#include "font.h"
#include <dirent.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_DEPTH 6

static bool is_font_file(const char *name) { return str_endsi(name, ".ttf") || str_endsi(name, ".otf") || str_endsi(name, ".ttc"); }

static bool is_folder(DIR *dir, const struct dirent *entry) {
    if (entry->d_type != DT_LNK && entry->d_type != DT_UNKNOWN) return entry->d_type == DT_DIR;
    struct stat info;
    return !fstatat(dirfd(dir), entry->d_name, &info, 0) && S_ISDIR(info.st_mode);
}

static void collect(Arena *a, const char *folder, int depth, StrList *out) {
    DIR *dir = depth < MAX_DEPTH ? opendir(folder) : NULL;
    if (!dir) return;
    for (const struct dirent *entry; (entry = readdir(dir));) {
        if (entry->d_name[0] == '.') continue;
        if (is_font_file(entry->d_name)) list_push(out, path_join(a, folder, entry->d_name));
        else if (is_folder(dir, entry)) collect(a, path_join(a, folder, entry->d_name), depth + 1, out);
    }
    closedir(dir);
}

// The usual places instead of fontconfig, whose configuration would take longer to read than all the fonts.
void font_files(Arena *a, StrList *out) {
    const char *home = env_get(a, "HOME"), *data = env_get(a, "XDG_DATA_HOME");
    if (data) collect(a, path_join(a, data, "fonts"), 0, out);
    else if (home) collect(a, path_join(a, home, ".local/share/fonts"), 0, out);
    if (home) collect(a, path_join(a, home, ".fonts"), 0, out);
    collect(a, "/usr/local/share/fonts", 0, out);
    collect(a, "/usr/share/fonts", 0, out);
    collect(a, "/run/current-system/sw/share/X11/fonts", 0, out);  // NixOS
}

bool font_map(const char *path, FontData *out) {
    int file = open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0) return false;
    struct stat info;
    void *data = MAP_FAILED;
    if (!fstat(file, &info) && info.st_size > 0) data = mmap(NULL, (size_t)info.st_size, PROT_READ, MAP_PRIVATE, file, 0);
    close(file);
    if (data == MAP_FAILED) return false;
    *out = (FontData){data, (size_t)info.st_size};
    return true;
}
void font_unmap(FontData data) { munmap((void *)data.ptr, data.len); }
