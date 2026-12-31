// The font reader, with a small font made here and with damaged ones.
#include "draw/font/font.h"
#include "base/error.h"
#include "base/str_list.h"
#include "base/text.h"
#include "draw/font/font_files.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void check(bool ok, const char *what) {
    if (ok) return;
    printf("FAIL %s\n", what);
    failures++;
}
static bool near(float a, float b, float within) {
    return fabsf(a - b) <= within;
}

static u32 random_state = 12345;
static u32 random_below(u32 n) {
    random_state = random_state * 1664525 + 1013904223;
    return (random_state >> 8) % n;
}

// ---- a font made by hand

// Glyph 0 is empty, 1 ("A") is a box from (100, 0) to (600, 700), 2 ("B") is that box at half its
// size and 50 to the right, 3 ("o") is round. "AB" is kerned by -40. The variable kind has weights
// from 400 to 900, where "A" grows 100 wider.
typedef struct {
    u8 bytes[2048];
    size_t len;
} FontFile;

static void put16(FontFile *f, int v) {
    f->bytes[f->len++] = (u8)(v >> 8);
    f->bytes[f->len++] = (u8)v;
}
static void put32(FontFile *f, u32 v) {
    put16(f, (int)(v >> 16));
    put16(f, (int)(v & 0xffff));
}
static void put_list(FontFile *f, const int *v, size_t n) {
    for (size_t i = 0; i < n; i++)
        put16(f, v[i]);
}
#define PUT(f, ...) put_list(f, (const int[]){__VA_ARGS__}, COUNT(((const int[]){__VA_ARGS__})))

static void put_box_glyph(FontFile *f) {
    PUT(f, 1, 100, 0, 600, 700, 3, 0);       // one contour, its bounds, last point, no instructions
    PUT(f, 0x0101, 0x0101);                  // four points on the curve
    PUT(f, 100, 0, 500, 0, 0, 700, 0, -700); // x and y as differences
}
static void put_half_box_glyph(FontFile *f) {
    PUT(f, -1, 100, 0, 350, 350);
    PUT(f, 0x000b, 1, 50, 0, 0x2000); // glyph 1, words, offsets, one scale: 0.5
}
static void put_round_glyph(FontFile *f) {
    PUT(f, 1, 0, 0, 400, 400, 3, 0);
    PUT(f, 0x0000, 0x0000); // only control points: the curve passes halfway between them
    PUT(f, 0, 0, 400, 0, 0, 400, 0, -400);
}
static void put_character_map(FontFile *f, bool wide) {
    if (wide) {
        PUT(f, 0, 1, 3, 10, 0, 12, 12, 0);
        const u32 groups[] = {16 + 24, 0, 2, 'A', 'B', 1, 'o', 'o', 3};
        for (size_t i = 0; i < COUNT(groups); i++)
            put32(f, groups[i]);
        return;
    }
    PUT(f, 0, 1, 3, 1, 0, 12);
    PUT(f, 4, 40, 0, 6, 4, 1, 2, 'B', 'o', 0xffff, 0, 'A', 'o', 0xffff, 1 - 'A', 3 - 'o', 1, 0, 0,
        0);
}

static void end_table(FontFile *f, int index, const char *tag, size_t start) {
    size_t end = f->len;
    f->len = 12 + (size_t)index * 16;
    memcpy(f->bytes + f->len, tag, 4);
    f->len += 4;
    put32(f, 0);
    put32(f, (u32)start);
    put32(f, (u32)(end - start));
    f->len = (end + 3) & ~(size_t)3;
}

static void put_variations(FontFile *f) {
    size_t start = f->len;
    PUT(f, 1, 0, 16, 2, 1, 20, 0, 0); // fvar: one axis of 20 bytes
    memcpy(f->bytes + f->len, "wght", 4);
    f->len += 4;
    PUT(f, 400, 0, 400, 0, 900, 0, 0, 0);
    end_table(f, 8, "fvar", start);
    start = f->len;
    PUT(f, 1, 0, 1, 0, 0, 30, 4, 0, 0, 30); // gvar: data from byte 30 on
    PUT(f, 0, 0, 15, 15, 15);               // only glyph 1 has some: 30 bytes
    PUT(f, 1, 10, 20, 0xa000,
        0x4000); // one set of changes with its own list of points, for the heaviest weight
    static const u8 changes[20] = {
        0, 7, 0, 100, 100, 0, 0, 100, 0, 0, 0x87}; // all points: x moves by these, y not at all
    memcpy(f->bytes + f->len, changes, sizeof changes);
    f->len += sizeof changes;
    end_table(f, 9, "gvar", start);
}

typedef enum { FONT_PLAIN, FONT_WIDE_MAP, FONT_VARIABLE } FontKind;

static FontData make_font(FontFile *f, FontKind kind) {
    int tables = kind == FONT_VARIABLE ? 10 : 8;
    *f = (FontFile){.len = 12 + (size_t)tables * 16};
    size_t start = f->len, glyph[5] = {0};
    put_character_map(f, kind == FONT_WIDE_MAP);
    end_table(f, 0, "cmap", start);
    size_t glyf = f->len;
    void (*const shapes[])(FontFile *) = {put_box_glyph, put_half_box_glyph, put_round_glyph};
    for (int i = 0; i < 3; i++) {
        shapes[i](f);
        glyph[i + 2] = f->len - glyf;
    }
    end_table(f, 1, "glyf", glyf);
    start = f->len;
    PUT(f, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1000); // head: units per em
    for (int i = 0; i < 17; i++)
        put16(f, 0); // ends with short offsets in "loca"
    end_table(f, 2, "head", start);
    start = f->len;
    PUT(f, 1, 0, 800, -200, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4);
    end_table(f, 3, "hhea", start);
    start = f->len;
    PUT(f, 500, 0, 700, 100, 400, 100, 420, 0);
    end_table(f, 4, "hmtx", start);
    start = f->len;
    PUT(f, 0, 1, 0, 20, 1, 1, 0, 0, 0, 1, 2, -40);
    end_table(f, 5, "kern", start);
    start = f->len;
    for (int i = 0; i < 5; i++)
        put16(f, (int)(glyph[i] / 2));
    end_table(f, 6, "loca", start);
    start = f->len;
    PUT(f, 0, 0x5000, 4);
    end_table(f, 7, "maxp", start);
    if (kind == FONT_VARIABLE) put_variations(f);
    size_t len = f->len;
    f->len = 0;
    PUT(f, 1, 0, tables, 0, 0, 0);
    return (FontData){f->bytes, len};
}

static void test_font_values(FontKind kind) {
    FontFile file;
    Font f;
    Err err = {""};
    bool open = font_open(&f, make_font(&file, kind), 0, &err);
    check(open, "the font made here can be opened");
    if (!open) {
        printf("     %s\n", err.msg);
        return;
    }
    check(f.units_per_em == 1000 && f.ascent == 800 && f.descent == -200, "header values");
    check(font_glyph(&f, 'A') == 1 && font_glyph(&f, 'B') == 2 && font_glyph(&f, 'o') == 3,
          "characters to glyphs");
    check(font_glyph(&f, 'C') == 0 && font_glyph(&f, 0x10ffff) == 0, "missing characters");
    check(font_advance(&f, 1) == 700 && font_advance(&f, 2) == 400 && font_advance(&f, 3) == 420,
          "advance widths");
    check(font_kerning(&f, 1, 2) == -40 && font_kerning(&f, 2, 1) == 0, "kerning");

    Arena a = {0};
    Outline o = {.arena = &a};
    check(!font_outline(&f, 0, &a, &o), "the empty glyph has no outline");
    check(font_outline(&f, 1, &a, &o), "a simple glyph");
    OutlineBox b = outline_box(&o);
    check(b.left == 100 && b.bottom == 0 && b.right == 600 && b.top == 700,
          "bounds of a simple glyph");
    check(font_outline(&f, 2, &a, &o), "a composite glyph");
    b = outline_box(&o);
    check(b.left == 100 && b.bottom == 0 && b.right == 350 && b.top == 350,
          "bounds of a composite glyph");
    check(font_outline(&f, 3, &a, &o) && o.count >= 5, "a round glyph");
    arena_release(&a);
}

static void test_variable_font(void) {
    FontFile file;
    Font f;
    Arena a = {0};
    if (!font_open(&f, make_font(&file, FONT_VARIABLE), 0, NULL)) {
        check(false, "the variable font can be opened");
        return;
    }
    static const struct {
        int weight;
        float width;
    } expected[] = {{400, 0}, {650, 50}, {900, 100}, {1000, 100}, {100, 0}};
    for (size_t i = 0; i < COUNT(expected); i++) {
        Outline o = {.arena = &a};
        font_set_weight(&f, expected[i].weight);
        font_outline(&f, 1, &a, &o);
        OutlineBox b = outline_box(&o);
        check(near(b.left, 100, 0.1f) && near(b.right, 600 + expected[i].width, 0.1f)
                  && near(b.top, 700, 0.1f),
              "outline of a variable font");
        check(near(font_advance(&f, 1), 700 + expected[i].width, 0.6f),
              "advance of a variable font");
    }
    arena_release(&a);
}

// ---- damaged fonts

// Uses everything a font offers. Only the checkers can find fault here: results of a damaged font
// may be nonsense.
static void use_font(FontData data) {
    Arena a = {0};
    int fonts = MIN(font_collection_size(data), 2);
    for (int index = 0; index < fonts; index++) {
        Font f;
        if (!font_open(&f, data, index, NULL)) continue;
        if (f.weight_axis >= 0) font_set_weight(&f, 600);
        static const u32 samples[] = {'A',  'B',   'V',   'o',    'e',    'g',    '%',
                                      0xe9, 0x416, 0x3a9, 0x65e5, 0xd55c, 0x1f600};
        u32 before = 0;
        for (size_t i = 0; i < COUNT(samples); i++) {
            u32 glyph = i % 5 == 4 ? random_below(70000) : font_glyph(&f, samples[i]);
            Outline o = {.arena = &a};
            if (font_outline(&f, glyph, &a, &o)) outline_box(&o);
            font_advance(&f, glyph);
            font_kerning(&f, before, glyph);
            before = glyph;
            arena_reset(&a);
        }
    }
    arena_release(&a);
}

// Copies the file into memory of exactly its size, so that the address checker sees every read past
// the end.
static void damage_font(const u8 *original, size_t len, int rounds) {
    for (int round = 0; round < rounds; round++) {
        size_t kept = round % 4 == 0 ? random_below((u32)len) : len;
        u8 *copy = malloc(MAX(kept, 1));
        if (!copy) return;
        memcpy(copy, original, kept);
        // Half of the changes go into the first bytes, where the table of contents is.
        for (u32 i = 0, n = 1 + random_below(12); i < n && kept; i++) {
            size_t at = random_below(2) ? random_below((u32)kept)
                                        : random_below((u32)MIN(kept, 512));
            copy[at] = random_below(3) ? (u8)random_below(256) : 0xff;
        }
        use_font((FontData){copy, kept});
        free(copy);
    }
}

static void test_damaged_fonts(void) {
    FontFile file;
    for (int kind = FONT_PLAIN; kind <= FONT_VARIABLE; kind++) {
        FontData made = make_font(&file, (FontKind)kind);
        use_font(made);
        damage_font(made.ptr, made.len, 3000);
    }

    static const char *const wanted[] = {
        "DejaVuSans.ttf", "Inter-Regular.otf",          "InterVariable.ttf", "NotoSans-Regular.ttf",
        "segoeui.ttf",    "LiberationSans-Regular.ttf", "arial.ttf"};
    Arena a = {0};
    StrList files = {.arena = &a};
    font_files(&a, &files);
    for (size_t i = 0; i < files.len; i++) {
        FontData data;
        bool use = false;
        for (size_t w = 0; w < COUNT(wanted); w++)
            use |= str_ends(files.at[i], wanted[w]);
        if (!use || !font_file_map(files.at[i], &data)) continue;
        if (data.len < 4u << 20) damage_font(data.ptr, data.len, 150);
        font_file_unmap(data);
    }
    arena_release(&a);
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 1; // more of them: font 20
    for (int kind = FONT_PLAIN; kind <= FONT_VARIABLE; kind++)
        test_font_values((FontKind)kind);
    test_variable_font();
    for (int i = 0; i < rounds; i++)
        test_damaged_fonts();
    if (!failures) printf("font: all passed\n");
    return failures != 0;
}
