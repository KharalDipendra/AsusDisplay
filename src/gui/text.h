// Text as the app needs it: finds the system's fonts, picks one per character, places the glyphs of a line and keeps their pictures.
#pragma once
#include "../base/base.h"
#include "i18n.h"

typedef enum { WEIGHT_REGULAR, WEIGHT_MEDIUM, WEIGHT_SEMIBOLD, WEIGHT_COUNT } Weight;

typedef struct {
    u16 glyph;
    u8 face;                                                // which open font
    bool space, wrap_after;                                 // white space; a line may end after this glyph
    float x;                                                // pixels from the start of the line
    u32 byte;                                               // where its character starts in the text
} Glyph;

// One shaped line. Shared and read-only; valid until the end of the next frame.
typedef struct {
    u64 key;                                                // equal keys look the same
    const Glyph *glyphs;
    int count;
    u32 bytes;                                              // length of the text
    float size;                                             // pixels per em
    float width;                                            // sum of the advances
} TextLine;

bool text_start(Err *err);                                  // false: no usable font on this system
void text_stop(void);
void text_set_language(Language l);                         // decides between Chinese, Japanese and Korean shapes of the same character
void text_set_subpixel(bool on);                            // ClearType-style colour fringes instead of plain grey smoothing
bool text_subpixel(void);

const TextLine *text_shape(const char *s, Weight weight, float pixel_size);
void text_end_frame(void);                                  // forgets lines that were not used in the last two frames
int text_height(float point_size, float scale);             // line height in pixels
int text_baseline(float pixel_size, int line_height);       // from the top of the line, for the main font

float text_caret_x(const TextLine *t, u32 byte);            // where the caret stands before this byte
u32 text_byte_at(const TextLine *t, float x);               // the nearest caret position

// The next piece of a line that has to fit into `width`: glyphs [start, end) are drawn, and `next` begins the following line.
typedef struct { int start, end, next; float width; } TextPiece;
TextPiece text_wrap(const TextLine *t, int start, float width);

// A glyph's picture. `mask` holds one byte per pixel, or three (red, green, blue) when `subpixel` is set. NULL: nothing to draw.
typedef struct { const u8 *mask; i16 left, top, width, height; bool subpixel; } GlyphImage;
GlyphImage glyph_image(const Glyph *g, float pixel_size, int quarter);  // `quarter`: how far right of a whole pixel, in quarters

size_t text_memory(void);                                   // bytes held for glyph pictures and shaped lines
