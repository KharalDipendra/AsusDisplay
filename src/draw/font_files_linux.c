#include "font.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_DEPTH 6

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
        if (font_file_name(entry->d_name))
            list_push(out, path_join(a, folder, entry->d_name));
        else if (is_folder(dir, entry))
            collect(a, path_join(a, folder, entry->d_name), depth + 1, out);
    }
    closedir(dir);
}

static void add_folder(StrList *folders, const char *path) {
    if (!list_has(folders, path)) list_push(folders, path);
}

// The folders that the system's list of fonts names. NixOS keeps every font in a folder of its own
// and only says so there.
static void add_configured(StrList *folders, const char *home, const char *file) {
    Arena *a = folders->arena;
    const char *p = read_text(a, file), *end;
    while (p && (p = strstr(p, "<dir")) && (p = strchr(p, '>')) && (end = strchr(++p, '<'))) {
        if (*p == '/') add_folder(folders, str_dupn(a, p, (size_t)(end - p)));
        if (home && str_starts(p, "~/"))
            add_folder(folders, path_join(a, home, str_dupn(a, p + 2, (size_t)(end - p - 2))));
    }
}

// The usual places instead of fontconfig itself, whose rules would take longer to read than all the
// fonts.
void font_files(Arena *a, StrList *out) {
    StrList folders = {.arena = a};
    const char *home = env_get(a, "HOME"), *own = env_get(a, "XDG_DATA_HOME"),
               *shared = env_get(a, "XDG_DATA_DIRS");
    const char *config = env_get(a, "FONTCONFIG_FILE");
    if (own)
        add_folder(&folders, path_join(a, own, "fonts"));
    else if (home)
        add_folder(&folders, path_join(a, home, ".local/share/fonts"));
    if (home) add_folder(&folders, path_join(a, home, ".fonts"));
    StrList data = str_split(a, shared ? shared : "/usr/local/share:/usr/share", ':');
    for (size_t i = 0; i < data.len; i++)
        if (*data.at[i] == '/') add_folder(&folders, path_join(a, data.at[i], "fonts"));
    add_folder(&folders, "/usr/local/share/fonts");
    add_folder(&folders, "/usr/share/fonts");
    if (home) add_folder(&folders, path_join(a, home, ".nix-profile/share/fonts"));
    add_folder(&folders, "/run/current-system/sw/share/X11/fonts");
    add_configured(&folders, home, config ? config : "/etc/fonts/fonts.conf");
    StrList parts = list_dir(a, "/etc/fonts/conf.d");
    for (size_t i = 0; i < parts.len; i++)
        add_configured(&folders, home, path_join(a, "/etc/fonts/conf.d", parts.at[i]));
    for (size_t i = 0; i < folders.len; i++)
        collect(a, folders.at[i], 0, out);
}

bool font_map(const char *path, FontData *out) {
    int file = open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0) return false;
    struct stat info;
    void *data = MAP_FAILED;
    if (!fstat(file, &info) && info.st_size > 0)
        data = mmap(NULL, (size_t)info.st_size, PROT_READ, MAP_PRIVATE, file, 0);
    close(file);
    if (data == MAP_FAILED) return false;
    *out = (FontData){data, (size_t)info.st_size};
    return true;
}
void font_unmap(FontData data) {
    munmap((void *)data.ptr, data.len);
}
