// Paints glyphs and icons: a colour through a mask that says how much of each pixel is covered.
#include "blend.h"
#include "shapes.h"
#include "base/types.h"
#include <math.h>

// ---- contrast

// Blending as screens store colours makes light text on dark look thicker, and dark text on light
// thinner, than it is. These tables correct the coverage for the brightness of the text, with the
// constants that DirectWrite uses for a gamma of 1.8.
static void fill_channel(u8 table[256], float brightness, float contrast) {
    const float a = 0.148054f, b = -0.894594f, c = 1.475907f, d = -0.324668f;
    for (int i = 0; i < 256; i++) {
        float cover = (float)i / 255;
        cover = cover * (contrast + 1) / (cover * contrast + 1);
        cover += cover * (1 - cover) * ((brightness * a + b) * cover + brightness * c + d);
        table[i] = (u8)(CLAMP(cover, 0, 1) * 255 + 0.5f);
    }
}

static void fill_contrast(Contrast *out, Color color, bool subpixel) {
    float red = (float)(color >> 16 & 255) / 255, green = (float)(color >> 8 & 255) / 255,
          blue = (float)(color & 255) / 255;
    float brightness = 0.3f * red + 0.59f * green + 0.11f * blue;
    float contrast = (subpixel ? 0.5f : 1.0f) * CLAMP(4 * (0.75f - brightness), 0, 1);
    *out = (Contrast){.known = true, .color = color, .subpixel = subpixel};
    if (subpixel) {
        fill_channel(out->channel[0], red, contrast);
        fill_channel(out->channel[1], green, contrast);
        fill_channel(out->channel[2], blue, contrast);
    } else {
        fill_channel(out->channel[0], brightness, contrast);
    }
}

static const Contrast *find_contrast(ContrastCache *cache, Color color, bool subpixel) {
    color &= 0xffffff;
    for (size_t i = 0; i < COUNT(cache->at); i++) {
        const Contrast *known = &cache->at[i];
        if (known->known && known->color == color && known->subpixel == subpixel) return known;
    }
    Contrast *made = &cache->at[cache->next];
    cache->next = (cache->next + 1) % COUNT(cache->at);
    fill_contrast(made, color, subpixel);
    return made;
}

// ---- masks

// `at`: where the mask lies on the picture.
static void paint_grey_mask(const u8 *mask, Rect at, Color color, const Contrast *contrast,
                            Picture picture, Rect area) {
    area = rect_intersect(at, area);
    const u8 *corrected = contrast->channel[0];
    u32 solid = color | OPAQUE, alpha = color >> 24;
    for (int y = area.y; y < area.y + area.h; y++) {
        const u8 *cover = mask + (size_t)(y - at.y) * (size_t)at.w + (area.x - at.x);
        u32 *row = picture_row(picture, y) + area.x;
        for (int x = 0; x < area.w; x++)
            if (cover[x]) row[x] = mix(solid, row[x], scale255(corrected[cover[x]], alpha));
    }
}

static inline u32 mix_channel(u32 color, u32 under, int shift, u32 alpha) {
    u32 sum = scale255(color >> shift & 255, alpha) + scale255(under >> shift & 255, 255 - alpha);
    return sum << shift;
}

// Three bytes per pixel: how much of its red, green and blue stripe is covered.
static void paint_subpixel_mask(const u8 *mask, Rect at, Color color, const Contrast *contrast,
                                Picture picture, Rect area) {
    area = rect_intersect(at, area);
    const u8 *red = contrast->channel[0], *green = contrast->channel[1],
             *blue = contrast->channel[2];
    u32 alpha = color >> 24;
    for (int y = area.y; y < area.y + area.h; y++) {
        const u8 *cover = mask + 3 * ((size_t)(y - at.y) * (size_t)at.w + (size_t)(area.x - at.x));
        u32 *row = picture_row(picture, y) + area.x;
        for (int x = 0; x < area.w; x++, cover += 3) {
            if (!(cover[0] | cover[1] | cover[2])) continue;
            row[x] = OPAQUE | mix_channel(color, row[x], 16, scale255(red[cover[0]], alpha))
                     | mix_channel(color, row[x], 8, scale255(green[cover[1]], alpha))
                     | mix_channel(color, row[x], 0, scale255(blue[cover[2]], alpha));
        }
    }
}

// ---- shapes

void paint_icon(const IconDrawing *icon, IconCache *icons, ContrastCache *contrasts,
                Picture picture, Rect area) {
    const u8 *mask = icon_mask(icons, icon->icon, icon->at.w);
    if (!mask) return;
    const Contrast *contrast = find_contrast(contrasts, icon->color, false);
    paint_grey_mask(mask, icon->at, icon->color, contrast, picture, area);
}

void paint_text(const TextShape *text, TextEngine *engine, ContrastCache *contrasts,
                Picture picture, Rect area) {
    const TextLine *line = text->line;
    bool subpixel = text_subpixel(engine);
    const Contrast *contrast = find_contrast(contrasts, text->color, subpixel);
    float origin = text->x - text_x(line, text->start);
    float spare = 0.5f * line->size + 1; // letters lean out of their own width
    float first = (float)area.x - spare, last = (float)(area.x + area.w) + spare;
    for (int i = text->start; i < text->end; i++) {
        const Glyph *glyph = &line->glyphs[i];
        float x = origin + glyph->x;
        if (glyph->space || x > last || origin + text_x(line, i + 1) < first) continue;

        int quarters = (int)ceilf(x * 4 - 0.5f), pixel = quarters >> 2;
        const GlyphImage *image = glyph_image(engine, glyph, line->size, quarters & 3);
        if (!image->mask) continue;
        Rect at = {pixel + image->left, text->baseline + image->top, image->width, image->height};
        if (subpixel)
            paint_subpixel_mask(image->mask, at, text->color, contrast, picture, area);
        else
            paint_grey_mask(image->mask, at, text->color, contrast, picture, area);
    }
}
