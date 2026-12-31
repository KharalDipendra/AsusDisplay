// Turns a text into a line of placed glyphs, and remembers the lines from frame to frame.
#include "text_engine.h"
#include "base/text.h"
#include "base/utf8.h"
#include <string.h>

// ---- where a line may end

// Closing brackets, full stops and the like.
static bool may_not_start_line(u32 c) {
    static const u32 MARKS[] = {0x3001, 0x3002, 0xff0c, 0xff0e, 0xff01,
                                0xff1f, 0xff09, 0x300d, 0x30fc, 0x30fb};
    for (size_t i = 0; i < COUNT(MARKS); i++)
        if (c == MARKS[i]) return true;
    return false;
}

static bool may_wrap_between(u32 c, u32 next) {
    const u32 en_dash = 0x2013, em_dash = 0x2014;
    if (!next || is_space((int)next)) return false; // the break belongs after the space
    if (c == '-' || c == en_dash) return next < '0' || next > '9';
    if (is_space((int)c) || c == em_dash) return true;
    return (is_east_asian(c) || is_east_asian(next)) && !may_not_start_line(next);
}

// ---- placing

// `glyphs` has room for all characters of the text.
static void place_glyphs(TextLine *line, FontSet *fonts, const char *text, Weight weight,
                         Glyph *glyphs) {
    const char *p = text;
    float x = 0;
    int count = 0, last_face = -1;
    u32 last_glyph = 0, byte = 0;
    for (u32 c = utf8_next(&p), next; c; c = next) {
        u32 next_byte = (u32)(p - text);
        next = utf8_next(&p);
        if (c < ' ') c = ' ';
        int number = font_set_choose(fonts, c, weight);
        Face *face = &fonts->faces[number];
        u32 glyph = face_glyph(face, c);
        float scale = line->size / (float)face->font.units_per_em;
        if (number == last_face) x += face_kerning(face, last_glyph, glyph) * scale;
        glyphs[count++] = (Glyph){.index = (u16)glyph,
                                  .face = (u8)number,
                                  .space = is_space((int)c),
                                  .wrap_after = may_wrap_between(c, next),
                                  .x = x,
                                  .byte = byte};
        x += face_advance(face, glyph) * scale;
        last_face = number;
        last_glyph = glyph;
        byte = next_byte;
    }
    line->glyphs = glyphs;
    line->count = count;
    line->width = x;
}

// ---- remembering

static u64 hash_bytes(u64 hash, const char *bytes, size_t count) {
    for (; count >= 8; count -= 8, bytes += 8) {
        u64 word;
        memcpy(&word, bytes, 8);
        hash = (hash ^ word) * 0x9e3779b97f4a7c15ull;
        hash ^= hash >> 32;
    }
    for (; count; count--, bytes++)
        hash = (hash ^ (u8)*bytes) * 0x100000001b3ull;
    return hash ^ hash >> 29;
}

static u64 line_key(const FontSet *fonts, const char *text, size_t bytes, Weight weight,
                    float pixel_size) {
    u32 size_bits;
    memcpy(&size_bits, &pixel_size, sizeof size_bits);
    u64 style = (u64)size_bits << 32 | (u64)(fonts->generation & 0xffff) << 16 | (u64)weight << 8
                | (u64)fonts->han;
    return hash_bytes((0xcbf29ce484222325ull ^ style) * 0x9e3779b97f4a7c15ull, text, bytes);
}

// Where the line with this key is, or belongs.
static TextLine **find_slot(LineTable *table, u64 key) {
    size_t i = key % COUNT(table->slots);
    while (table->slots[i] && table->slots[i]->key != key)
        i = (i + 1) % COUNT(table->slots);
    return &table->slots[i];
}

static TextLine *copy_line(Arena *a, const TextLine *line) {
    TextLine *copy = NEW(a, TextLine);
    Glyph *glyphs = NEW_ARRAY(a, Glyph, line->count);
    if (line->count) memcpy(glyphs, line->glyphs, sizeof(Glyph) * (size_t)line->count);
    *copy = *line;
    copy->glyphs = glyphs;
    return copy;
}

const TextLine *text_shape(TextEngine *engine, const char *text, Weight weight, float pixel_size) {
    LineCache *cache = &engine->lines;
    LineTable *table = &cache->tables[cache->current], *last = &cache->tables[!cache->current];
    size_t bytes = strlen(text);
    u64 key = line_key(&engine->fonts, text, bytes, weight, pixel_size);
    TextLine **slot = find_slot(table, key);
    if (*slot) return *slot;

    const TextLine *before = *find_slot(last, key);
    TextLine *line;
    if (before) {
        line = copy_line(&table->arena, before);
    } else {
        line = NEW(&table->arena, TextLine);
        *line = (TextLine){.key = key, .bytes = (u32)bytes, .size = pixel_size};
        // Damaged UTF-8 makes a character of each byte.
        Glyph *glyphs = NEW_ARRAY(&table->arena, Glyph, bytes);
        place_glyphs(line, &engine->fonts, text, weight, glyphs);
    }
    // A page never has this many. Those beyond are not shared, so that searching stays quick.
    const int most = (int)COUNT(table->slots) * 3 / 4;
    if (table->count < most) {
        table->count++;
        *slot = line;
    }
    return line;
}

static void clear_table(LineTable *table) {
    arena_reset(&table->arena);
    memset(table->slots, 0, sizeof table->slots);
    table->count = 0;
}

bool text_end_frame(TextEngine *engine) {
    LineCache *cache = &engine->lines;
    cache->current = !cache->current;
    clear_table(&cache->tables[cache->current]);
    return font_set_search(&engine->fonts);
}

void line_cache_release(LineCache *cache) {
    for (size_t i = 0; i < COUNT(cache->tables); i++)
        arena_release(&cache->tables[i].arena);
}
