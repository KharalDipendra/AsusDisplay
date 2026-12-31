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

TextEngine *text_engine_new(Err *err); // NULL: no usable font on this system
void text_engine_free(TextEngine *engine);

// Chinese, Japanese and Korean share characters but draw some of them differently. This says whose
// forms to use.
typedef enum { HAN_JAPANESE, HAN_SIMPLIFIED, HAN_TRADITIONAL, HAN_KOREAN, HAN_COUNT } HanStyle;
void text_set_han_style(TextEngine *engine, HanStyle style); // from the next line on

// Coloured fringes that make use of a screen's red, green and blue stripes, instead of plain grey
// smoothing.
void text_set_subpixel(TextEngine *engine, bool on);
bool text_subpixel(const TextEngine *engine);

// ---- lines

typedef enum { WEIGHT_REGULAR, WEIGHT_MEDIUM, WEIGHT_SEMIBOLD, WEIGHT_COUNT } Weight;

typedef struct {
    u16 index;       // within its font
    u8 face;         // which of the engine's fonts
    bool space;      // white space: nothing to draw
    bool wrap_after; // a line may end after it
    float x;         // pixels from the start of the line
    u32 byte;        // where its character starts in the text
} Glyph;

typedef struct {
    u64 key; // equal keys look the same
    const Glyph *glyphs;
    int count;
    u32 bytes;   // length of the text
    float size;  // pixels per em
    float width; // pixels
} TextLine;

// Places the characters of a text on one line. The result is shared and read-only, and valid until
// the end of the next frame.
const TextLine *text_shape(TextEngine *engine, const char *text, Weight weight, float pixel_size);

// Forgets the lines that were not used in the last two frames.
void text_end_frame(TextEngine *engine);

// ---- measuring

// Where glyph number `i` starts; for the one after the last, where the line ends.
static inline float text_x(const TextLine *line, int i) {
    return i < line->count ? line->glyphs[i].x : line->width;
}

float text_caret_x(const TextLine *line, u32 byte); // where the caret stands before this byte
u32 text_byte_at(const TextLine *line, float x);    // the nearest place for the caret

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
    i16 left, top, width, height; // left and top: from the pen, which stands on the baseline
} GlyphImage;
// `quarter`: how far right of a whole pixel, in quarters. Valid until the next call.
const GlyphImage *glyph_image(TextEngine *engine, const Glyph *glyph, float pixel_size,
                              int quarter);
