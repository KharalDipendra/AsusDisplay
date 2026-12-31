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
    // The table of this frame; the other one is the last frame's.
    int current;
} LineCache;

typedef struct {
    // 0: free.
    u64 key;
    GlyphImage image;
} GlyphSlot;

#define GLYPH_SLOT_BITS 12
typedef struct {
    GlyphSlot slots[1 << GLYPH_SLOT_BITS];
    // How many are in use, and the size of their masks.
    size_t count, bytes;
    // The masks.
    Arena arena;
    // For one glyph at a time.
    Arena scratch;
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
