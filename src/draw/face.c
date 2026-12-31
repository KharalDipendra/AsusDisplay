#include "face.h"
#include "font/font_files.h"
#include <stdlib.h>

bool face_open(Face *face, const char *path, int number) {
    FontData data;
    if (!path || !font_file_map(path, &data)) return false;
    number = MIN(number, font_collection_size(data) - 1);
    *face = (Face){.path = path, .number = number};
    if (font_open(&face->font, data, number, NULL)) return true;
    font_file_unmap(data);
    return false;
}

void face_close(Face *face) {
    font_file_unmap(face->font.data);
    free(face->advances);
    *face = (Face){0};
}

void face_set_weight(Face *face, int weight) {
    font_set_weight(&face->font, weight);
    if (face->font.weight_position == 0) return;
    face->advances = malloc(sizeof(float) * (size_t)face->font.glyph_count);
    for (int i = 0; face->advances && i < face->font.glyph_count; i++)
        face->advances[i] = -1;
}

u32 face_glyph(Face *face, u32 codepoint) {
    KnownGlyph *known = &face->glyphs[codepoint % COUNT(face->glyphs)];
    if (known->codepoint != codepoint)
        *known = (KnownGlyph){codepoint, font_glyph(&face->font, codepoint)};
    return known->glyph;
}

float face_kerning(Face *face, u32 left, u32 right) {
    u32 pair = ~(left << 16 | right);
    KnownPair *known = &face->pairs[(left * 31 + right) % COUNT(face->pairs)];
    if (known->pair != pair) *known = (KnownPair){pair, font_kerning(&face->font, left, right)};
    return known->kerning;
}

float face_advance(Face *face, u32 glyph) {
    if (!face->advances || glyph >= (u32)face->font.glyph_count)
        return font_advance(&face->font, glyph);
    float *known = &face->advances[glyph];
    if (*known < 0) *known = font_advance(&face->font, glyph);
    return *known;
}
