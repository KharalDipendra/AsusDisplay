// Paints glyphs and icons: a colour through a mask that says how much of each pixel is covered.
#include "blend.h"
#include "shapes.h"
#include "base/types.h"
#include <math.h>

// ---- contrast

// Blending as screens store colours makes light text on dark look thicker, and dark text on light
// thinner, than it is. These tables correct the coverage for the brightness of the text, with the
// constants that DirectWrite uses for a gamma of 1.8. They include how much the text's own colour
// lets through.
static void fill_channel(u8 table[256], u32 alpha, float brightness, float contrast) {
    const float a = 0.148054f, b = -0.894594f, c = 1.475907f, d = -0.324668f;
    for (int i = 0; i < 256; i++) {
        float cover = (float)i / 255;
        cover = cover * (contrast + 1) / (cover * contrast + 1);
        cover += cover * (1 - cover) * ((brightness * a + b) * cover + brightness * c + d);
        table[i] = (u8)scale255((u32)(CLAMP(cover, 0, 1) * 255 + 0.5f), alpha);
    }
}

static void fill_contrast(Contrast *out, Color color, bool subpixel) {
    float red = (float)(color >> 16 & 255) / 255, green = (float)(color >> 8 & 255) / 255,
          blue = (float)(color & 255) / 255;
    float brightness = 0.3f * red + 0.59f * green + 0.11f * blue;
    u32 alpha = color >> 24;
    float contrast = (subpixel ? 0.5f : 1.0f) * CLAMP(4 * (0.75f - brightness), 0, 1);
    *out = (Contrast){.known = true, .color = color, .subpixel = subpixel};
    if (subpixel) {
        fill_channel(out->channel[0], alpha, red, contrast);
        fill_channel(out->channel[1], alpha, green, contrast);
        fill_channel(out->channel[2], alpha, blue, contrast);
    } else {
        fill_channel(out->channel[0], alpha, brightness, contrast);
    }
}

static const Contrast *find_contrast(ContrastCache *cache, Color color, bool subpixel) {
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
static void paint_mask(const u8 *mask, Rect at, const Contrast *contrast, Picture picture,
                       Rect area) {
    area = rect_intersect(at, area);
    if (!area.w || !area.h) return;
    int bytes = contrast->subpixel ? 3 : 1; // for each pixel
    u32 solid = contrast->color | FULL_ALPHA;
    const u8 *cover = mask + (ptrdiff_t)bytes * ((area.y - at.y) * at.w + area.x - at.x);
    for (int y = area.y; y < area.y + area.h; y++, cover += bytes * at.w) {
        u32 *row = picture_row(picture, y) + area.x;
        if (contrast->subpixel)
            stripe_row(row, area.w, solid, cover, contrast->channel);
        else
            glyph_row(row, area.w, solid, cover, contrast->channel[0]);
    }
}

// ---- shapes

void paint_icon(const IconDrawing *icon, IconCache *icons, ContrastCache *contrasts,
                Picture picture, Rect area) {
    const u8 *mask = icon_mask(icons, icon->icon, icon->at.w);
    if (!mask) return;
    const Contrast *contrast = find_contrast(contrasts, icon->color, false);
    paint_mask(mask, icon->at, contrast, picture, area);
}

void paint_text(const TextShape *text, TextEngine *engine, ContrastCache *contrasts,
                Picture picture, Rect area) {
    const TextLine *line = text->line;
    const Contrast *contrast = find_contrast(contrasts, text->color, text_subpixel(engine));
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
        paint_mask(image->mask, at, contrast, picture, area);
    }
}
