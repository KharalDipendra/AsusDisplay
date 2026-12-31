// Mouse pointers from the user's cursor theme. Theme files come from the user's folders, so every
// offset in them is checked.
#include "desktop_linux.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/number.h"
#include "base/text.h"
#include <stdlib.h>
#include <string.h>

// Names to look for, the current ones first.
static const struct {
    const char *names[3];
} SHAPES[CURSOR_COUNT] = {
    [CURSOR_ARROW] = {{"default", "left_ptr"}},
    [CURSOR_HAND] = {{"pointer", "hand2", "hand1"}},
    [CURSOR_TEXT] = {{"text", "xterm", "ibeam"}},
    [CURSOR_RESIZE_H] = {{"ew-resize", "sb_h_double_arrow", "size_hor"}},
    [CURSOR_RESIZE_V] = {{"ns-resize", "sb_v_double_arrow", "size_ver"}},
    [CURSOR_RESIZE_NWSE] = {{"nwse-resize", "size_fdiag", "bottom_right_corner"}},
    [CURSOR_RESIZE_NESW] = {{"nesw-resize", "size_bdiag", "bottom_left_corner"}},
    [CURSOR_MOVE] = {{"move", "fleur", "size_all"}},
    [CURSOR_FORBIDDEN] = {{"not-allowed", "crossed_circle", "forbidden"}},
};

// The user's own choice comes before the desktop's.
void cursor_settings(DesktopSettings *s) {
    const char *theme = getenv("XCURSOR_THEME"), *size = getenv("XCURSOR_SIZE");
    i64 number;
    if (!str_empty(theme)) copy_text(s->cursor_theme, sizeof s->cursor_theme, theme);
    if (!str_empty(size) && parse_number(size, &number) && number > 0 && number < 1024)
        s->cursor_size = (int)number;
    if (!s->cursor_theme[0]) copy_text(s->cursor_theme, sizeof s->cursor_theme, "default");
    if (!s->cursor_size) s->cursor_size = (int)(24 * s->scale + 0.5f);
}

// ---- files

// An Xcursor file: takes the picture nearest to `size`.
static bool cursor_parse(Arena *a, Bytes file, int size, CursorImage *out) {
    enum {
        MAGIC = 0x72756358,
        IMAGE = 0xFFFD0002,
        FILE_HEADER = 16,
        ENTRY = 12,
        IMAGE_HEADER = 36,
        MAX_SIDE = 1024
    };
    if (file.len < FILE_HEADER || get32(file.ptr) != MAGIC) return false;
    size_t entries = get32(file.ptr + 12), table = get32(file.ptr + 4), best = 0;
    if (table > file.len || entries > (file.len - table) / ENTRY) return false;
    int best_distance = -1;
    for (size_t i = 0; i < entries; i++) {
        const u8 *entry = file.ptr + table + i * ENTRY;
        int distance = abs((int)(get32(entry + 4) & 0xFFFF) - size);
        if (get32(entry) != IMAGE || (best_distance >= 0 && distance >= best_distance)) continue;
        best = get32(entry + 8);
        best_distance = distance;
    }
    if (best_distance < 0 || best > file.len || file.len - best < IMAGE_HEADER) return false;
    const u8 *image = file.ptr + best;
    u32 width = get32(image + 16), height = get32(image + 20), hot_x = get32(image + 24),
        hot_y = get32(image + 28);
    if (!width || !height || width > MAX_SIDE || height > MAX_SIDE || hot_x >= width
        || hot_y >= height)
        return false;
    size_t bytes = (size_t)width * height * 4;
    if (file.len - best - IMAGE_HEADER < bytes) return false;
    *out = (CursorImage){(int)width, (int)height, (int)hot_x, (int)hot_y,
                         NEW_ARRAY(a, u32, (size_t)width * height)};
    memcpy(out->pixels, image + IMAGE_HEADER, bytes);
    return true;
}

static StrList icon_folders(Arena *a) {
    StrList folders = {.arena = a};
    const char *path = env_get(a, "XCURSOR_PATH"), *home = env_get(a, "HOME"),
               *data = env_get(a, "XDG_DATA_HOME");
    if (path) return str_split(a, path, ':');
    if (data) list_push(&folders, path_join(a, data, "icons"));
    if (home && !data) list_push(&folders, path_join(a, home, ".local/share/icons"));
    if (home) list_push(&folders, path_join(a, home, ".icons"));
    const char *shared = env_get(a, "XDG_DATA_DIRS");
    StrList roots = str_split(a, shared ? shared : "/usr/local/share:/usr/share", ':');
    for (size_t i = 0; i < roots.len; i++)
        list_push(&folders, path_join(a, roots.at[i], "icons"));
    list_push(&folders, "/usr/share/icons");
    list_push(&folders, "/usr/share/pixmaps");
    return folders;
}

// The themes that a theme builds on: the Inherits line of its index.theme.
static StrList parent_themes(Arena *a, const StrList *folders, const char *theme) {
    for (size_t i = 0; i < folders->len; i++) {
        const char *text = read_text(a, str_fmt(a, "%s/%s/index.theme", folders->at[i], theme));
        const char *line = text ? strstr(text, "Inherits") : NULL;
        const char *value = line ? strchr(line, '=') : NULL;
        if (!value) continue;
        StrList names = str_split(a, str_dupn(a, value + 1, strcspn(value + 1, "\r\n")), ',');
        for (size_t n = 0; n < names.len; n++)
            names.at[n] = str_trim(a, names.at[n]);
        return names;
    }
    return (StrList){0};
}

static bool load_from_theme(Arena *a, const StrList *folders, Cursor c, const char *theme, int size,
                            int depth, CursorImage *out) {
    if (str_empty(theme) || strchr(theme, '/') || depth > 6)
        return false; // themes can inherit in circles
    for (size_t n = 0; n < COUNT(SHAPES[c].names) && SHAPES[c].names[n]; n++) {
        for (size_t i = 0; i < folders->len; i++) {
            Bytes file;
            const char *path = str_fmt(a, "%s/%s/cursors/%s", folders->at[i], theme,
                                       SHAPES[c].names[n]);
            if (read_bytes(a, path, &file, NULL) && cursor_parse(a, file, size, out)) return true;
        }
    }
    StrList parents = parent_themes(a, folders, theme);
    for (size_t i = 0; i < parents.len; i++)
        if (load_from_theme(a, folders, c, parents.at[i], size, depth + 1, out)) return true;
    return false;
}

bool cursor_load(Arena *a, Cursor c, const char *theme, int size, CursorImage *out) {
    StrList folders = icon_folders(a);
    return load_from_theme(a, &folders, c, theme, size, 0, out);
}
