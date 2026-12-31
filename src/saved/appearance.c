#include "appearance.h"
#include "base/text.h"

static const struct {
    const char *id, *label, *older_ids[2];
} THEMES[THEME_COUNT] = {
    [THEME_ROSE_PINE] = {"rose-pine", "Rosé Pine", {NULL}},
    [THEME_ROSE_PINE_LIGHT] = {"rose-pine-light", "Rosé Light", {"rose-pine-dawn", "dawn"}},
    [THEME_ROG] = {"rog", "ROG", {NULL}},
    [THEME_STANDARD] = {"standard", "Standard", {NULL}},
    [THEME_PROART] = {"proart", "ProArt", {"pro-art"}},
    [THEME_AUTO] = {"auto", "Auto", {NULL}},
};
static const struct {
    const char *id, *label;
} TEXT_RENDERINGS[TEXT_RENDERING_COUNT] = {
    [TEXT_GRAYSCALE] = {"grayscale", "Smooth"},
    [TEXT_SUBPIXEL] = {"subpixel", "ClearType"},
    [TEXT_AUTO] = {"auto", "System"},
};

const char *theme_id(Theme t) {
    return THEMES[t].id;
}
const char *theme_label(Theme t) {
    return THEMES[t].label;
}
bool theme_from_id(const char *id, Theme *out) {
    for (int i = 0; id && i < THEME_COUNT; i++) {
        const char *const *older = THEMES[i].older_ids;
        if (!str_eq(id, THEMES[i].id) && !str_eq(id, older[0]) && !str_eq(id, older[1])) continue;
        *out = (Theme)i;
        return true;
    }
    return false;
}

const char *text_rendering_id(TextRendering r) {
    return TEXT_RENDERINGS[r].id;
}
const char *text_rendering_label(TextRendering r) {
    return TEXT_RENDERINGS[r].label;
}
bool text_rendering_from_id(const char *id, TextRendering *out) {
    for (int i = 0; i < TEXT_RENDERING_COUNT; i++) {
        if (!str_eq(id, TEXT_RENDERINGS[i].id)) continue;
        *out = (TextRendering)i;
        return true;
    }
    return false;
}
