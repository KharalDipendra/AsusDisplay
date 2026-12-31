#include "platform.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <sys/stat.h>
#endif

enum { COMMAND_LIMIT_MS = 15000 };  // helpers such as gsettings answer at once; one that hangs must not take the app with it

// ---------------------------------------------------------------- folders

static char *config_dir_path(Arena *a) {
#ifdef _WIN32
    const char *base = env_get(a, "APPDATA"), *home = env_get(a, "USERPROFILE"), *fallback = temp_dir(a);
#else
    const char *base = env_get(a, "XDG_CONFIG_HOME"), *home = env_get(a, "HOME"), *fallback = "/tmp";
#endif
    if (!base && home) base = path_join(a, home, ".config");
    return path_join(a, base ? base : fallback, "asusdisplay");
}

char *config_dir(Arena *a) {
    static Mutex lock = MUTEX_INIT;
    static char created[1024];  // the folder is created once, and again only if the environment changes
    char *dir = config_dir_path(a);
    mutex_lock(&lock);
    if (!str_eq(created, dir)) {
        make_dirs(dir, NULL);
        copy_text(created, sizeof created, dir);
    }
    mutex_unlock(&lock);
    return dir;
}
char *config_path(Arena *a, const char *file) { return path_join(a, config_dir(a), file); }

// ---------------------------------------------------------------- JSON files

bool utf8_valid(const Bytes *text) {
    const char *s = (const char *)text->ptr;
    while (*s) {
        const char *start = s;
        if (utf8_next(&s) == 0xFFFD && s - start == 1) return false;
    }
    return s == (const char *)text->ptr + text->len;
}

Json *load_json(Arena *a, const char *file) {
    Bytes text;
    if (!read_bytes(a, config_path(a, file), &text, NULL) || !utf8_valid(&text)) return NULL;
    return json_parse(a, (const char *)text.ptr, NULL);
}

bool write_json(const char *path, const Json *value, Err *err) {
    Arena t = {0};
    char *parent = str_dupn(&t, path, (size_t)(path_name(path) - path));
    size_t len = strlen(parent);
    if (len > 1) parent[len - 1] = 0;
    bool ok = (!*parent || make_dirs(parent, err))
        && (write_text(path, json_text(&t, value, true), err) || fail_context(err, "%s", path));
    arena_release(&t);
    return ok;
}
bool save_json(const char *file, const Json *value, Err *err) {
    Arena t = {0};
    bool ok = write_json(config_path(&t, file), value, err);
    arena_release(&t);
    return ok;
}

// ---------------------------------------------------------------- commands

char *run_command(Arena *a, const char *const *argv) {
    ProcResult r = proc_run(a, argv, COMMAND_LIMIT_MS);
    return r.code == 0 ? str_trim(a, utf8_clean(a, (const u8 *)r.out, strlen(r.out))) : NULL;
}
