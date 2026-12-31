// Finds and reads the files of cursor themes. They come from the person's folders, so every offset
// in them is checked.
#include "cursor_theme.h"
#include "wire_linux.h"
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

void choose_cursor_theme(DesktopSettings *s) {
    enum { USUAL_SIZE = 24, LARGEST = 1024 };
    const char *theme = getenv("XCURSOR_THEME"), *size = getenv("XCURSOR_SIZE");
    i64 number;
    if (!str_empty(theme)) copy_text(s->cursor_theme, sizeof s->cursor_theme, theme);
    if (!str_empty(size) && parse_number(size, &number) && number > 0 && number < LARGEST)
        s->cursor_size = (int)number;
    if (!s->cursor_theme[0]) copy_text(s->cursor_theme, sizeof s->cursor_theme, "default");
    if (!s->cursor_size) s->cursor_size = (int)(USUAL_SIZE * s->scale + 0.5f);
}

// ---- the file format
// Xcursor: a header, a table of contents, and the chunks that it points to. A picture is a chunk of
// its own for each size, and for each step where the pointer is animated.

enum {
    MAGIC = 0x72756358, // "Xcur"
    HEADER_SIZE = 16,
    HEADER_TABLE_START = 4,
    HEADER_TABLE_LEN = 12,

    ENTRY_SIZE = 12,
    ENTRY_KIND = 0,
    ENTRY_NOMINAL_SIZE = 4,
    ENTRY_POSITION = 8,
    KIND_IMAGE = 0xFFFD0002,

    IMAGE_HEADER_SIZE = 36,
    IMAGE_WIDTH = 16,
    IMAGE_HEIGHT = 20,
    IMAGE_HOT_X = 24,
    IMAGE_HOT_Y = 28,
    MAX_SIDE = 1024,
};

// Where the picture nearest to `size` starts, 0 when there is none.
static size_t find_image(Bytes file, int size) {
    if (file.len < HEADER_SIZE || get32(file.ptr) != MAGIC) return 0;
    size_t table = get32(file.ptr + HEADER_TABLE_START);
    size_t entries = get32(file.ptr + HEADER_TABLE_LEN);
    if (table > file.len || entries > (file.len - table) / ENTRY_SIZE) return 0;

    size_t nearest = 0;
    int nearest_distance = -1;
    for (size_t i = 0; i < entries; i++) {
        const u8 *entry = file.ptr + table + i * ENTRY_SIZE;
        if (get32(entry + ENTRY_KIND) != KIND_IMAGE) continue;
        int distance = abs((int)(get32(entry + ENTRY_NOMINAL_SIZE) & 0xFFFF) - size);
        if (nearest_distance >= 0 && distance >= nearest_distance) continue;
        nearest = get32(entry + ENTRY_POSITION);
        nearest_distance = distance;
    }
    return nearest;
}

bool cursor_parse(Arena *a, Bytes file, int size, CursorImage *out) {
    size_t start = find_image(file, size);
    if (!start || start > file.len || file.len - start < IMAGE_HEADER_SIZE) return false;
    const u8 *image = file.ptr + start;
    u32 width = get32(image + IMAGE_WIDTH), height = get32(image + IMAGE_HEIGHT);
    u32 hot_x = get32(image + IMAGE_HOT_X), hot_y = get32(image + IMAGE_HOT_Y);
    if (!width || !height || width > MAX_SIDE || height > MAX_SIDE) return false;
    if (hot_x >= width || hot_y >= height) return false;

    size_t pixels = (size_t)width * height;
    if (file.len - start - IMAGE_HEADER_SIZE < pixels * 4) return false;
    *out = (CursorImage){.width = (int)width,
                         .height = (int)height,
                         .hot_x = (int)hot_x,
                         .hot_y = (int)hot_y,
                         .pixels = NEW_ARRAY(a, u32, pixels)};
    memcpy(out->pixels, image + IMAGE_HEADER_SIZE, pixels * 4);
    return true;
}

// ---- themes

// Where themes are, in the order to look.
static StrList icon_folders(Arena *a) {
    const char *path = env_get(a, "XCURSOR_PATH");
    if (path) return str_split(a, path, ':');

    StrList folders = {.arena = a};
    const char *home = env_get(a, "HOME"), *data = env_get(a, "XDG_DATA_HOME");
    if (data)
        list_push(&folders, path_join(a, data, "icons"));
    else if (home)
        list_push(&folders, path_join(a, home, ".local/share/icons"));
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

static bool load_from_folders(Arena *a, const StrList *folders, Cursor c, const char *theme,
                              int size, CursorImage *out) {
    for (size_t n = 0; n < COUNT(SHAPES[c].names) && SHAPES[c].names[n]; n++) {
        for (size_t i = 0; i < folders->len; i++) {
            const char *path = str_fmt(a, "%s/%s/cursors/%s", folders->at[i], theme,
                                       SHAPES[c].names[n]);
            Bytes file;
            if (read_bytes(a, path, &file, NULL) && cursor_parse(a, file, size, out)) return true;
        }
    }
    return false;
}

// `depth` says how many themes led to this one: they can inherit in circles.
static bool load_from_theme(Arena *a, const StrList *folders, Cursor c, const char *theme, int size,
                            int depth, CursorImage *out) {
    enum { DEEPEST = 6 };
    if (str_empty(theme) || strchr(theme, '/') || depth > DEEPEST) return false;
    if (load_from_folders(a, folders, c, theme, size, out)) return true;
    StrList parents = parent_themes(a, folders, theme);
    for (size_t i = 0; i < parents.len; i++)
        if (load_from_theme(a, folders, c, parents.at[i], size, depth + 1, out)) return true;
    return false;
}

bool cursor_load(Arena *a, Cursor c, const char *theme, int size, CursorImage *out) {
    StrList folders = icon_folders(a);
    return load_from_theme(a, &folders, c, theme, size, 0, out);
}
