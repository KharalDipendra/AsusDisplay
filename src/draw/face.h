// A font in use, with what was looked up in it.
#pragma once
#include "font/font.h"

// Looking these up in the font takes several searches. The same few letters come again and again,
// so what was found is kept in the place that the letter's number gives, until another needs it.
typedef struct {
    u32 codepoint, glyph;
} KnownGlyph;
typedef struct {
    // The glyphs, inverted, so that 0 is none.
    u32 pair;
    float kerning;
} KnownPair;

typedef struct {
    Font font;
    const char *path;
    // Within a collection file.
    int number;
    // Of variable fonts, where working one out takes a while; -1: not known yet.
    float *advances;
    KnownGlyph glyphs[256];
    KnownPair pairs[512];
} Face;

// Opens font `number` of a file, or its last one if it has fewer.
bool face_open(Face *face, const char *path, int number);
void face_close(Face *face);
// For variable fonts only.
void face_set_weight(Face *face, int weight);

// What font.h has under the names font_..., remembered.
u32 face_glyph(Face *face, u32 codepoint);
float face_kerning(Face *face, u32 left, u32 right);
float face_advance(Face *face, u32 glyph);
