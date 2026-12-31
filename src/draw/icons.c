// The shapes of the icons and their pictures.
#include "icons.h"
#include "path.h"
#include "base/arena.h"
#include <stdlib.h>

#define MAX_ICON_SIZE 256 // pixels

// An icon is one path, or two that are painted on top of each other.
typedef struct {
    FillRule rule;
    const char *data;
} IconPath;
typedef struct {
    // The path data's own width and height.
    int grid;
    IconPath paths[2];
} IconShape;

// clang-format off
static const IconShape SHAPES[ICON_COUNT] = {
    [ICON_LOGO] = {24, {
        {FILL_EVENODD, "M3 4.5A2.5 2.5 0 0 1 5.5 2h13A2.5 2.5 0 0 1 21 4.5v11a2.5 2.5 0 0 1-2.5 2.5h-4.75v2h2.75a1 1 0 1 1 0 2h-9"
        "a1 1 0 1 1 0-2h2.75v-2H5.5A2.5 2.5 0 0 1 3 15.5v-11ZM5.5 4a.5.5 0 0 0-.5.5v11a.5.5 0 0 0 .5.5h13"
        "a.5.5 0 0 0 .5-.5v-11a.5.5 0 0 0-.5-.5h-13ZM11 6h2l3.2 8h-2.1l-.8-2h-2.6l-.8 2H7.8L11 6Zm1 2.75-.62 1.55h1.24"
        "L12 8.75Z"},
    }},
    [ICON_SUN] = {16, {
        {FILL_NONZERO, "M8 1a.75.75 0 0 1 .75.75v1.5a.75.75 0 0 1-1.5 0v-1.5A.75.75 0 0 1 8 1Zm0 10.5"
        "a3.5 3.5 0 1 0 0-7 3.5 3.5 0 0 0 0 7Zm0-1.5a2 2 0 1 1 0-4 2 2 0 0 1 0 4Zm0 2.75a.75.75 0 0 1 .75.75v1.5"
        "a.75.75 0 0 1-1.5 0v-1.5a.75.75 0 0 1 .75-.75ZM3.25 8a.75.75 0 0 1-.75.75H1a.75.75 0 0 1 0-1.5h1.5"
        "a.75.75 0 0 1 .75.75Zm12 0a.75.75 0 0 1-.75.75H13a.75.75 0 0 1 0-1.5h1.5a.75.75 0 0 1 .75.75ZM3.05 3.05"
        "a.75.75 0 0 1 1.06 0l1.06 1.06a.75.75 0 0 1-1.06 1.06L3.05 4.11a.75.75 0 0 1 0-1.06Zm7.78 7.78"
        "a.75.75 0 0 1 1.06 0l1.06 1.06a.75.75 0 1 1-1.06 1.06l-1.06-1.06a.75.75 0 0 1 0-1.06Zm1.06-7.78"
        "a.75.75 0 0 1 0 1.06l-1.06 1.06a.75.75 0 0 1-1.06-1.06l1.06-1.06a.75.75 0 0 1 1.06 0ZM5.17 10.83"
        "a.75.75 0 0 1 0 1.06l-1.06 1.06a.75.75 0 0 1-1.06-1.06l1.06-1.06a.75.75 0 0 1 1.06 0Z"},
    }},
    [ICON_DROP] = {16, {
        {FILL_EVENODD, "M8 1.5a.73.73 0 0 0-.55.27C6.3 3.1 3.5 6.6 3.5 9.5a4.5 4.5 0 0 0 9 0c0-2.9-2.8-6.4-3.95-7.73A.73.73 0 0 0 8 1.5Z"
        "m0 1.95c1.25 1.53 3 4.1 3 6.05a3 3 0 0 1-6 0c0-1.95 1.75-4.52 3-6.05Z"},
    }},
    [ICON_CROSSHAIR] = {16, {
        {FILL_EVENODD, "M8 1.75a6.25 6.25 0 1 0 0 12.5 6.25 6.25 0 0 0 0-12.5Zm0 1.5a4.75 4.75 0 1 1 0 9.5 4.75 4.75 0 0 1 0-9.5Z"},
        {FILL_NONZERO, "M8 6.5a1.5 1.5 0 1 0 0 3 1.5 1.5 0 0 0 0-3ZM7.25 0h1.5v3.5h-1.5zM7.25 12.5h1.5V16h-1.5zM0 7.25h3.5v1.5H0z"
        "M12.5 7.25H16v1.5h-3.5z"},
    }},
    [ICON_SHIELD] = {16, {
        {FILL_EVENODD, "M8 1.25a.75.75 0 0 1 .3.06l5.25 2.25A.75.75 0 0 1 14 4.25v3.9c0 3.55-2.34 5.88-5.73 6.82a.75.75 0 0 1-.54 0"
        "C4.34 14.03 2 11.7 2 8.15v-3.9a.75.75 0 0 1 .45-.69L7.7 1.31a.75.75 0 0 1 .3-.06ZM3.5 4.75v3.4"
        "c0 2.75 1.74 4.58 4.5 5.42 2.76-.84 4.5-2.67 4.5-5.42v-3.4L8 2.82 3.5 4.75Z"},
    }},
    [ICON_GLASSES] = {16, {
        {FILL_EVENODD, "M1 6.5A1.5 1.5 0 0 1 2.5 5h3.75A1.5 1.5 0 0 1 7.7 6.1L8 7l.3-.9A1.5 1.5 0 0 1 9.75 5h3.75A1.5 1.5 0 0 1 15 6.5v3"
        "A2.5 2.5 0 0 1 12.5 12h-2a2.5 2.5 0 0 1-2.32-1.57L8 10l-.18.43A2.5 2.5 0 0 1 5.5 12h-2A2.5 2.5 0 0 1 1 9.5v-3Z"
        "m1.5 0v3a1 1 0 0 0 1 1h2a1 1 0 0 0 1-1v-3h-4Zm7 0v3a1 1 0 0 0 1 1h2a1 1 0 0 0 1-1v-3h-4Z"},
    }},
    [ICON_PIP] = {16, {
        {FILL_EVENODD, "M2.5 2.5A1.5 1.5 0 0 0 1 4v8a1.5 1.5 0 0 0 1.5 1.5h11A1.5 1.5 0 0 0 15 12V4a1.5 1.5 0 0 0-1.5-1.5h-11ZM2.5 4h11"
        "v8h-11V4Zm5.75 3.5A.75.75 0 0 0 7.5 8.25v2.5c0 .41.34.75.75.75h4a.75.75 0 0 0 .75-.75v-2.5a.75.75 0 0 0-.75-.75"
        "h-4Z"},
    }},
    [ICON_KEYBOARD] = {16, {
        {FILL_EVENODD, "M2.5 3A1.5 1.5 0 0 0 1 4.5v7A1.5 1.5 0 0 0 2.5 13h11a1.5 1.5 0 0 0 1.5-1.5v-7A1.5 1.5 0 0 0 13.5 3h-11Zm0 1.5h11"
        "v7h-11v-7Z"},
        {FILL_NONZERO, "M4 6h1.5v1.5H4V6Zm3.25 0h1.5v1.5h-1.5V6Zm3.25 0H12v1.5h-1.5V6ZM4 9h1.5v1.5H4V9Zm2.5 0h3v1.5h-3V9Zm4 0H12v1.5"
        "h-1.5V9Z"},
    }},
    [ICON_MONITOR] = {16, {
        {FILL_EVENODD, "M2.5 2A1.5 1.5 0 0 0 1 3.5v7A1.5 1.5 0 0 0 2.5 12h4.75v1.5H5a.75.75 0 0 0 0 1.5h6a.75.75 0 0 0 0-1.5H8.75V12"
        "h4.75A1.5 1.5 0 0 0 15 10.5v-7A1.5 1.5 0 0 0 13.5 2h-11ZM2.5 3.5h11v7h-11v-7Z"},
    }},
    [ICON_LIGHTBAR] = {16, {
        {FILL_NONZERO, "M2.5 2.5A1.5 1.5 0 0 1 4 1h8a1.5 1.5 0 0 1 1.5 1.5v2A1.5 1.5 0 0 1 12 6H4a1.5 1.5 0 0 1-1.5-1.5v-2ZM4 2.5v2h8v-2"
        "H4Zm4 5.75a.75.75 0 0 1 .75.75v4.5a.75.75 0 0 1-1.5 0V9a.75.75 0 0 1 .75-.75Zm-3.18.42a.75.75 0 0 1 .43.97"
        "l-1.5 4a.75.75 0 1 1-1.4-.54l1.5-4a.75.75 0 0 1 .97-.43Zm6.36 0a.75.75 0 0 1 .97.43l1.5 4a.75.75 0 1 1-1.4.54"
        "l-1.5-4a.75.75 0 0 1 .43-.97Z"},
    }},
    [ICON_DIAL] = {16, {
        {FILL_EVENODD, "M8 1.5a6.5 6.5 0 1 0 0 13 6.5 6.5 0 0 0 0-13ZM8 3a5 5 0 1 1 0 10A5 5 0 0 1 8 3Z"},
        {FILL_NONZERO, "M8 4.25a.75.75 0 0 1 .75.75v2.25a.75.75 0 0 1-1.5 0V5a.75.75 0 0 1 .75-.75Zm0 2.25"
        "a1.5 1.5 0 1 0 0 3 1.5 1.5 0 0 0 0-3Z"},
    }},
    [ICON_BATTERY] = {16, {
        {FILL_EVENODD, "M2.5 4A1.5 1.5 0 0 0 1 5.5v5A1.5 1.5 0 0 0 2.5 12h9.5a1.5 1.5 0 0 0 1.5-1.5V9.75h.75A.75.75 0 0 0 15 9V7"
        "a.75.75 0 0 0-.75-.75h-.75V5.5A1.5 1.5 0 0 0 12 4H2.5Zm0 1.5H12v5H2.5v-5Z"},
        {FILL_NONZERO, "M4 6.75h2.25v2.5H4v-2.5Zm3.25 0h2.25v2.5H7.25v-2.5Z"},
    }},
    [ICON_LAYERS] = {16, {
        {FILL_NONZERO, "M7.66 1.33a.75.75 0 0 1 .68 0l6 3a.75.75 0 0 1 0 1.34l-6 3a.75.75 0 0 1-.68 0l-6-3a.75.75 0 0 1 0-1.34l6-3Z"
        "M3.42 5 8 7.29 12.58 5 8 2.71 3.42 5Zm-1.76 3.16a.75.75 0 0 1 1.01-.33L8 10.49l5.33-2.66a.75.75 0 1 1 .68 1.34"
        "l-5.67 2.83a.75.75 0 0 1-.68 0L2 9.17a.75.75 0 0 1-.34-1.01Zm0 3a.75.75 0 0 1 1.01-.33L8 13.49l5.33-2.66"
        "a.75.75 0 1 1 .68 1.34l-5.67 2.83a.75.75 0 0 1-.68 0L2 12.17a.75.75 0 0 1-.34-1.01Z"},
    }},
    [ICON_GEAR] = {16, {
        {FILL_EVENODD, "M7.15 1.35a.85.85 0 0 1 1.7 0l.25 1.38a5.3 5.3 0 0 1 1.3.54l1.14-.82a.85.85 0 0 1 1.2 1.2l-.82 1.14"
        "c.23.41.41.85.54 1.3l1.38.25a.85.85 0 0 1 0 1.7l-1.38.25c-.13.45-.31.89-.54 1.3l.82 1.14a.85.85 0 0 1-1.2 1.2"
        "l-1.14-.82c-.41.23-.85.41-1.3.54l-.25 1.38a.85.85 0 0 1-1.7 0l-.25-1.38a5.3 5.3 0 0 1-1.3-.54l-1.14.82"
        "a.85.85 0 0 1-1.2-1.2l.82-1.14a5.3 5.3 0 0 1-.54-1.3l-1.38-.25a.85.85 0 0 1 0-1.7l1.38-.25c.13-.45.31-.89.54-1.3"
        "l-.82-1.14a.85.85 0 0 1 1.2-1.2l1.14.82c.41-.23.85-.41 1.3-.54l.25-1.38ZM8 5.5"
        "a2.5 2.5 0 1 0 0 5 2.5 2.5 0 0 0 0-5Z"},
    }},
    [ICON_REFRESH] = {16, {
        {FILL_NONZERO, "M8 2.5a5.5 5.5 0 1 0 5.16 7.42.75.75 0 0 1 1.4.53A7 7 0 1 1 12.2 2.4V1.75a.75.75 0 0 1 1.5 0v2.75"
        "a.75.75 0 0 1-.75.75H10.2a.75.75 0 0 1 0-1.5h1.02A5.47 5.47 0 0 0 8 2.5Z"},
    }},
    [ICON_UNDO] = {16, {
        {FILL_NONZERO, "M5.78 2.47a.75.75 0 0 1 0 1.06L3.81 5.5H8.5a5 5 0 1 1 0 10H5.25a.75.75 0 0 1 0-1.5H8.5a3.5 3.5 0 1 0 0-7H3.81"
        "l1.97 1.97a.75.75 0 1 1-1.06 1.06l-3.25-3.25a.75.75 0 0 1 0-1.06l3.25-3.25a.75.75 0 0 1 1.06 0Z"},
    }},
    [ICON_CHEVRON] = {16, {
        {FILL_NONZERO, "M3.47 5.97a.75.75 0 0 1 1.06 0L8 9.44l3.47-3.47a.75.75 0 1 1 1.06 1.06l-4 4a.75.75 0 0 1-1.06 0l-4-4"
        "a.75.75 0 0 1 0-1.06Z"},
    }},
    [ICON_CHECK] = {16, {
        {FILL_NONZERO, "M13.53 4.47a.75.75 0 0 1 0 1.06l-6.5 6.5a.75.75 0 0 1-1.06 0l-3.5-3.5a.75.75 0 1 1 1.06-1.06L6.5 10.44l5.97-5.97"
        "a.75.75 0 0 1 1.06 0Z"},
    }},
    [ICON_IDENTIFY] = {16, {
        {FILL_EVENODD, "M2.5 2A1.5 1.5 0 0 0 1 3.5v7A1.5 1.5 0 0 0 2.5 12h4.75v1.5H5a.75.75 0 0 0 0 1.5h6a.75.75 0 0 0 0-1.5H8.75V12"
        "h4.75A1.5 1.5 0 0 0 15 10.5v-7A1.5 1.5 0 0 0 13.5 2h-11Zm0 1.5h11v7h-11v-7Z"},
        {FILL_NONZERO, "M8.75 4.75H7.6L6.5 5.6v1.1l1-.75V9.5h1.25V4.75Z"},
    }},
    [ICON_MINIMIZE] = {16, {
        {FILL_NONZERO, "M3 7.5h10v1H3z"},
    }},
    [ICON_MAXIMIZE] = {16, {
        {FILL_EVENODD, "M3 3h10v10H3V3Zm1 1v8h8V4H4Z"},
    }},
    [ICON_RESTORE] = {16, {
        {FILL_EVENODD, "M5 3h8v8h-2v-1h1V4H6v1H5V3ZM3 5h8v8H3V5Zm1 1v6h6V6H4Z"},
    }},
    [ICON_CLOSE] = {16, {
        {FILL_NONZERO, "M3.35 2.65 8 7.29l4.65-4.64.7.7L8.71 8l4.64 4.65-.7.7L8 8.71l-4.65 4.64-.7-.7L7.29 8 2.65 3.35l.7-.7Z"},
    }},
};
// clang-format on

// Joins two masks: a pixel is as empty as both together leave it.
static void add_mask(u8 *mask, const u8 *more, size_t count) {
    for (size_t i = 0; i < count; i++)
        mask[i] = (u8)(255 - (255 - mask[i]) * (255 - more[i]) / 255);
}

static u8 *draw_icon_mask(const IconShape *shape, int size) {
    size_t count = (size_t)size * (size_t)size;
    u8 *mask = calloc(1, count);
    if (!mask) return NULL;
    Arena scratch = {0};
    u8 *path_mask = arena_alloc(&scratch, count);
    for (size_t i = 0; i < COUNT(shape->paths) && shape->paths[i].data; i++) {
        Raster r;
        raster_start(&r, &scratch, size, size);
        raster_svg_path(&r, shape->paths[i].data, (float)size / (float)shape->grid, 0, 0);
        raster_finish(&r, shape->paths[i].rule, path_mask);
        add_mask(mask, path_mask, count);
    }
    arena_release(&scratch);
    return mask;
}

const u8 *icon_mask(IconCache *cache, Icon icon, int size) {
    if (icon <= ICON_NONE || icon >= ICON_COUNT || size < 1 || size > MAX_ICON_SIZE) return NULL;
    for (size_t i = 0; i < cache->count; i++) {
        const IconPicture *known = &cache->at[i];
        if (known->icon == icon && known->size == size) return known->mask;
    }
    u8 *mask = draw_icon_mask(&SHAPES[icon], size);
    if (!mask) return NULL;
    // Only a window that went through many scales gets this far.
    if (cache->count == COUNT(cache->at)) icon_cache_clear(cache);
    cache->at[cache->count++] = (IconPicture){icon, size, mask};
    return mask;
}

void icon_cache_clear(IconCache *cache) {
    while (cache->count)
        free(cache->at[--cache->count].mask);
}
