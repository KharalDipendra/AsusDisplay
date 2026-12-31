#include "config.h"
#include "environment.h"
#include "file.h"
#include "text.h"
#include "utf8.h"

char *config_dir(Arena *a) {
    char *dir = path_join(a, config_home(a), "asusdisplay");
    // If it cannot be created, writing a file into it fails and says why.
    if (!path_is_dir(dir)) make_dirs(dir, NULL);
    return dir;
}

char *config_path(Arena *a, const char *file) {
    return path_join(a, config_dir(a), file);
}

Json *load_json(Arena *a, const char *file) {
    Bytes text;
    if (!read_bytes(a, config_path(a, file), &text, NULL) || !utf8_valid(&text)) return NULL;
    return json_parse(a, (const char *)text.ptr, NULL);
}

bool save_json(const char *file, const Json *value, Err *err) {
    Arena t = {0};
    bool ok = write_json(config_path(&t, file), value, err);
    arena_release(&t);
    return ok;
}

bool write_json(const char *path, const Json *value, Err *err) {
    Arena t = {0};
    const char *folder = path_folder(&t, path);
    bool ok = str_empty(folder) || make_dirs(folder, err);
    if (ok && !save_text(path, json_text(&t, value, true), err)) ok = fail_context(err, "%s", path);
    arena_release(&t);
    return ok;
}
