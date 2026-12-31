// What a TextEngine is made of. Only text.c, text_lines.c and glyph_images.c look inside.
#pragma once
#include "font_set.h"
#include "text.h"
#include "base/arena.h"

// The lines shaped for one frame, found by their key.
typedef struct {
    Arena arena;
    TextLine *slots[1024];
    int count;
} LineTable;

// What was used neither in this frame nor in the last is gone with its arena.
typedef struct {
    LineTable tables[2];
    int current; // the table of this frame; the other one is the last frame's
} LineCache;

typedef struct {
    u64 key; // 0: free
    GlyphImage image;
} GlyphSlot;

#define GLYPH_SLOT_BITS 12
typedef struct {
    GlyphSlot slots[1 << GLYPH_SLOT_BITS];
    size_t count, bytes; // how many are in use, and the size of their masks
    Arena arena;         // the masks
    Arena scratch;       // for one glyph at a time
} GlyphCache;

struct TextEngine {
    FontSet fonts;
    bool subpixel;
    LineCache lines;
    GlyphCache glyphs;
};

void line_cache_release(LineCache *cache);
void glyph_cache_clear(GlyphCache *cache);
void glyph_cache_release(GlyphCache *cache);
