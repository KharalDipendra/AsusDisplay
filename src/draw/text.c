// The engine as a whole, and everything that only has to measure.
#include "text_engine.h"
#include "base/error.h"
#include <math.h>
#include <stdlib.h>

TextEngine *text_engine_new(Err *err) {
    TextEngine *engine = calloc(1, sizeof *engine);
    if (!engine) abort();
    if (font_set_open(&engine->fonts, err)) return engine;
    text_engine_free(engine);
    return NULL;
}

void text_engine_free(TextEngine *engine) {
    if (!engine) return;
    font_set_close(&engine->fonts);
    line_cache_release(&engine->lines);
    glyph_cache_release(&engine->glyphs);
    free(engine);
}

// Part of every line's key, so old lines stay valid for this frame.
void text_set_han_style(TextEngine *engine, HanStyle style) {
    engine->fonts.han = style;
}

void text_set_subpixel(TextEngine *engine, bool on) {
    if (on != engine->subpixel) glyph_cache_clear(&engine->glyphs);
    engine->subpixel = on;
}

bool text_subpixel(const TextEngine *engine) {
    return engine->subpixel;
}

// ---- heights

static float round_half_down(float x) { // 2.5 becomes 2
    return ceilf(x - 0.5f);
}

int text_line_height(float point_size, float scale) {
    const float golden_ratio = 1.618034f;
    return (int)round_half_down(roundf(point_size * golden_ratio) * scale);
}

int text_baseline(const TextEngine *engine, float pixel_size, int line_height) {
    const Font *font = &engine->fonts.faces[WEIGHT_REGULAR].font;
    float scale = pixel_size / (float)font->units_per_em;
    float ascent = (float)font->ascent * scale, descent = -(float)font->descent * scale;
    return (int)round_half_down(((float)line_height - ascent - descent) / 2 + ascent);
}

// ---- places on a line

float text_caret_x(const TextLine *line, u32 byte) {
    for (int i = 0; i < line->count; i++)
        if (line->glyphs[i].byte >= byte) return line->glyphs[i].x;
    return line->width;
}

u32 text_byte_at(const TextLine *line, float x) {
    for (int i = 0; i < line->count; i++) {
        float middle = 0.5f * (line->glyphs[i].x + text_x(line, i + 1));
        if (x < middle) return line->glyphs[i].byte;
    }
    return line->bytes;
}

// The first glyph of the line that follows: after the last place where a line may end, or in the
// middle of a word that is longer than the line.
static int next_piece(const TextLine *line, int start, float width) {
    const float rounding = 0.01f;
    int last_break = start;
    for (int i = start; i < line->count; i++) {
        const Glyph *glyph = &line->glyphs[i];
        float used = text_x(line, i + 1) - text_x(line, start);
        if (!glyph->space && used > width + rounding)
            return last_break > start ? last_break : MAX(i, start + 1);
        if (glyph->wrap_after) last_break = i + 1;
    }
    return line->count;
}

TextPiece text_wrap(const TextLine *line, int start, float width) {
    int next = next_piece(line, start, width), end = next;
    if (next == line->count) return (TextPiece){start, end, next};
    while (end > start && line->glyphs[end - 1].space)
        end--;
    return (TextPiece){start, end, next};
}
