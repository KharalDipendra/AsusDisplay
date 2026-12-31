// The app's icon, drawn at whatever size the tray or the window needs: a screen on a stand with an
// A on it.
#include "base/arena.h"
#include "draw/path.h"
#include "tray.h"

// The paths' own size; coverage of a pixel that is all inside.
enum { GRID = 512, FULL = 255 };

typedef struct {
    u32 color;
    FillRule rule;
    const char *path;
} Layer;

static const Layer LAYERS[] = {
    {0x403D52, FILL_NONZERO,
     "M120 30h272a90 90 0 0 1 90 90v272a90 90 0 0 1-90 90h-272a90 90 0 0 1-90-90v-272a90 90 0 0 1 90-90Z"},
    {0x1C1A2A, FILL_NONZERO,
     "M120 40h272a80 80 0 0 1 80 80v272a80 80 0 0 1-80 80h-272a80 80 0 0 1-80-80v-272a80 80 0 0 1 80-80Z"},
    {0x908CAA, FILL_NONZERO, "M245 338h22v43h-22ZM193 381h126a9 9 0 0 1 0 18h-126a9 9 0 0 1 0-18Z"},
    {0xC4A7E7, FILL_EVENODD,
     "M132 123h248a25 25 0 0 1 25 25v165a25 25 0 0 1-25 25h-248a25 25 0 0 1-25-25v-165a25 25 0 0 1 25-25Z"
     "M137 142h238a11 11 0 0 1 11 11v155a11 11 0 0 1-11 11h-238a11 11 0 0 1-11-11v-155a11 11 0 0 1 11-11Z"},
    {0xE0DEF4, FILL_EVENODD,
     "M238 169L274 169L333 292L293 292L280 261L232 261L217 292L179 292ZM256 210L245 235L267 235Z"},
};

// `over` on top of `under`, for colours that are not premultiplied.
static u32 blend(u32 under, u32 over, u32 cover) {
    if (!cover) return under;
    if (cover == FULL) return over | (u32)FULL << 24;
    u32 old = (under >> 24) * (FULL - cover) / FULL, alpha = cover + old, out = alpha << 24;
    for (int shift = 0; shift < 24; shift += 8) {
        u32 a = over >> shift & 0xFF, b = under >> shift & 0xFF;
        out |= (a * cover + b * old + alpha / 2) / alpha << shift;
    }
    return out;
}

u32 *app_icon(Arena *a, int size) {
    size_t count = (size_t)size * (size_t)size;
    u32 *pixels = NEW_ARRAY(a, u32, count);
    u8 *mask = NEW_ARRAY(a, u8, count);
    const ArenaMark start = arena_mark(a);
    for (size_t i = 0; i < COUNT(LAYERS); i++) {
        Raster r;
        raster_start(&r, a, size, size);
        raster_svg_path(&r, LAYERS[i].path, (float)size / GRID, 0, 0);
        raster_finish(&r, LAYERS[i].rule, mask);
        for (size_t p = 0; p < count; p++)
            pixels[p] = blend(pixels[p], LAYERS[i].color, mask[p]);
        arena_rewind(a, start);
    }
    return pixels;
}
