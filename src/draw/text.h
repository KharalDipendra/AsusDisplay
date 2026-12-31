// Text as the app needs it: finds the system's fonts, picks one for each character, places the
// characters of a line and keeps pictures of them.
//
//     TextEngine *engine = text_engine_new(&err);
//     const TextLine *line = text_shape(engine, "Brightness", WEIGHT_MEDIUM, 14 * scale);
//     ... line->width, text_wrap(), draw_text() of canvas.h
//     text_end_frame(engine);
#pragma once
#include "base/error.h"

typedef struct TextEngine TextEngine;

// NULL: no usable font on this system.
TextEngine *text_engine_new(Err *err);
void text_engine_free(TextEngine *engine);

// Chinese, Japanese and Korean share characters but draw some of them differently. This says whose
// forms to use.
typedef enum { HAN_JAPANESE, HAN_SIMPLIFIED, HAN_TRADITIONAL, HAN_KOREAN, HAN_COUNT } HanStyle;
// From the next line on.
void text_set_han_style(TextEngine *engine, HanStyle style);

// Coloured fringes that make use of a screen's red, green and blue stripes, instead of plain grey
// smoothing.
void text_set_subpixel(TextEngine *engine, bool on);
bool text_subpixel(const TextEngine *engine);

// ---- lines

typedef enum { WEIGHT_REGULAR, WEIGHT_MEDIUM, WEIGHT_SEMIBOLD, WEIGHT_COUNT } Weight;

typedef struct {
    // Within its font.
    u16 index;
    // Which of the engine's fonts.
    u8 face;
    // White space: nothing to draw.
    bool space;
    // A line may end after it.
    bool wrap_after;
    // Pixels from the start of the line.
    float x;
    // Where its character starts in the text.
    u32 byte;
} Glyph;

typedef struct {
    // Equal keys look the same.
    u64 key;
    const Glyph *glyphs;
    int count;
    // Length of the text.
    u32 bytes;
    // Pixels per em.
    float size;
    // Pixels.
    float width;
} TextLine;

// Places the characters of a text on one line. The result is shared and read-only, and valid until
// the end of the next frame.
const TextLine *text_shape(TextEngine *engine, const char *text, Weight weight, float pixel_size);

// Forgets the lines that were not used in the last two frames. Returns true when another frame is
// needed: some characters are still being looked for in the system's fonts, or were found. Until
// then they are empty boxes.
bool text_end_frame(TextEngine *engine);

// ---- measuring

// Where glyph number `i` starts; for the one after the last, where the line ends.
static inline float text_x(const TextLine *line, int i) {
    return i < line->count ? line->glyphs[i].x : line->width;
}

// Where the caret stands before this byte.
float text_caret_x(const TextLine *line, u32 byte);
// The nearest place for the caret.
u32 text_byte_at(const TextLine *line, float x);

// The next piece of a line that has to fit into a width. The glyphs from `start` up to `end` are
// drawn, and `next` begins the piece after it.
typedef struct {
    int start, end, next;
} TextPiece;
TextPiece text_wrap(const TextLine *line, int start, float width);

// Pixels from one line of a paragraph to the next.
int text_line_height(float point_size, float scale);
// How far below the top of its line the letters of the main font stand.
int text_baseline(const TextEngine *engine, float pixel_size, int line_height);

// ---- pictures

// `mask` holds one byte per pixel, or three (red, green, blue) with subpixel smoothing. NULL:
// nothing to draw.
typedef struct {
    const u8 *mask;
    // Left and top: from the pen, which stands on the baseline.
    i16 left, top, width, height;
} GlyphImage;
// `quarter`: how far right of a whole pixel, in quarters. Valid until the next call.
const GlyphImage *glyph_image(TextEngine *engine, const Glyph *glyph, float pixel_size,
                              int quarter);
