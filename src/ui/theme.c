#include "theme.h"
#include "base/text.h"

#define RGB(hex) (0xff000000u | (hex))
#define RGBA(hex) ((u32)(hex) >> 8 | (u32)(hex) << 24) // written as 0xRRGGBBAA, like on the web

enum { PALETTE_ROSE_PINE, PALETTE_ROG, PALETTE_STANDARD, PALETTE_PROART, PALETTE_DAWN };

// Every text colour has at least 4.5:1 contrast on base, surface and overlay, and every control
// border 3:1 (WCAG 2.1 AA); tests/theme.c checks that, so change a value only together with its
// neighbours.
static const Palette PALETTES[] = {
    [PALETTE_ROSE_PINE] =
        {
            .base = RGB(0x161420),
            .surface = RGB(0x1f1d2e),
            .overlay = RGB(0x28253d),
            .hover = RGB(0x312e4a),
            .border_subtle = RGB(0x343148),
            .border_control = RGB(0x726e8c),
            .text = RGB(0xeae8f8),
            .subtle = RGB(0xa8a4c2),
            .muted = RGB(0x908cae),
            .accent = RGB(0xc4a7e7),
            .accent_soft = RGBA(0xc4a7e724),
            .accent_hover = RGBA(0xc4a7e738),
            .foam = RGB(0x9ccfd8),
            .gold = RGB(0xf6c177),
            .love = RGB(0xf488a8),
            .love_soft = RGBA(0xf488a824),
            .love_hover = RGBA(0xf488a838),
            .backdrop = RGBA(0x0e0d16b3),
        },
    [PALETTE_ROG] =
        {
            .base = RGB(0x101014),
            .surface = RGB(0x191920),
            .overlay = RGB(0x23222d),
            .hover = RGB(0x2c2633),
            .border_subtle = RGB(0x35252d),
            .border_control = RGB(0x806671),
            .text = RGB(0xeeedf6),
            .subtle = RGB(0xa7b0c2),
            .muted = RGB(0x8e95a8),
            .accent = RGB(0xff6b84),
            .accent_soft = RGBA(0xff3b5c24),
            .accent_hover = RGBA(0xff3b5c38),
            .foam = RGB(0x9ccfd8),
            .gold = RGB(0xf6c177),
            .love = RGB(0xf488a8),
            .love_soft = RGBA(0xf488a824),
            .love_hover = RGBA(0xf488a838),
            .backdrop = RGBA(0x0e0d16b3),
        },
    [PALETTE_STANDARD] =
        {
            .base = RGB(0x12161d),
            .surface = RGB(0x1b212b),
            .overlay = RGB(0x242c39),
            .hover = RGB(0x2c3647),
            .border_subtle = RGB(0x313c4f),
            .border_control = RGB(0x6a7992),
            .text = RGB(0xebeff7),
            .subtle = RGB(0xa4afc2),
            .muted = RGB(0x8b97ab),
            .accent = RGB(0x6bb8ff),
            .accent_soft = RGBA(0x52a8ff24),
            .accent_hover = RGBA(0x52a8ff38),
            .foam = RGB(0x9ccfd8),
            .gold = RGB(0xf6c177),
            .love = RGB(0xf68fab),
            .love_soft = RGBA(0xf68fab24),
            .love_hover = RGBA(0xf68fab38),
            .backdrop = RGBA(0x0e0d16b3),
        },
    [PALETTE_PROART] =
        {
            .base = RGB(0x121212),
            .surface = RGB(0x1c1c1c),
            .overlay = RGB(0x262626),
            .hover = RGB(0x303030),
            .border_subtle = RGB(0x333333),
            .border_control = RGB(0x707070),
            .text = RGB(0xf2f2f2),
            .subtle = RGB(0xb0b0b0),
            .muted = RGB(0x949494),
            .accent = RGB(0xdcb848),
            .accent_soft = RGBA(0xd4af3724),
            .accent_hover = RGBA(0xd4af3738),
            .foam = RGB(0x9ccfd8),
            .gold = RGB(0xf6c177),
            .love = RGB(0xf48ba9),
            .love_soft = RGBA(0xf48ba924),
            .love_hover = RGBA(0xf48ba938),
            .backdrop = RGBA(0x0e0d16b3),
        },
    [PALETTE_DAWN] =
        {
            .base = RGB(0xfaf4ed),
            .surface = RGB(0xfffaf3),
            .overlay = RGB(0xf2e9e1),
            .hover = RGB(0xebe0d6),
            .border_subtle = RGB(0xdfdad9),
            .border_control = RGB(0x8b849e),
            .text = RGB(0x332e4a),
            .subtle = RGB(0x575279),
            .muted = RGB(0x625c82),
            .accent = RGB(0x6b4f91),
            .accent_soft = RGBA(0x6b4f911c),
            .accent_hover = RGBA(0x6b4f912c),
            .foam = RGB(0x286983),
            .gold = RGB(0x945b0b),
            .love = RGB(0xa52b50),
            .love_soft = RGBA(0xa52b5018),
            .love_hover = RGBA(0xa52b5026),
            .backdrop = RGBA(0x332e4a52),
        },
};

const Palette *palette = &PALETTES[PALETTE_ROSE_PINE];

static int auto_palette(ProductLine line) {
    switch (line) {
    case LINE_GAMING: return PALETTE_ROG;
    case LINE_PROART: return PALETTE_PROART;
    default: return PALETTE_STANDARD;
    }
}

void theme_apply(Theme t, ProductLine line) {
    static const u8 fixed[THEME_COUNT] = {
        [THEME_ROSE_PINE] = PALETTE_ROSE_PINE,
        [THEME_ROSE_PINE_LIGHT] = PALETTE_DAWN,
        [THEME_ROG] = PALETTE_ROG,
        [THEME_STANDARD] = PALETTE_STANDARD,
        [THEME_PROART] = PALETTE_PROART,
    };
    palette = &PALETTES[t == THEME_AUTO ? auto_palette(line) : fixed[t]];
}

// ---- names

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
    for (int i = 0; i < TEXT_RENDERING_COUNT; i++)
        if (str_eq(id, TEXT_RENDERINGS[i].id)) return *out = (TextRendering)i, true;
    return false;
}
