// Fonts, the shape rasteriser and the renderer. Needs no window. The font checks use a small font
// made here; the damage test also uses whatever fonts the system has.
#include "draw/draw.h"
#include "base/error.h"
#include "base/str_list.h"
#include "base/text.h"
#include "draw/font.h"
#include "draw/path.h"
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
    Outline o = {0};
    check(!font_outline(&f, 0, &a, &o), "the empty glyph has no outline");
    check(font_outline(&f, 1, &a, &o), "a simple glyph");
    FontBox b = outline_box(&o);
    check(b.x0 == 100 && b.y0 == 0 && b.x1 == 600 && b.y1 == 700, "bounds of a simple glyph");
    check(font_outline(&f, 2, &a, &o), "a composite glyph");
    b = outline_box(&o);
    check(b.x0 == 100 && b.y0 == 0 && b.x1 == 350 && b.y1 == 350, "bounds of a composite glyph");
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
        Outline o = {0};
        font_set_weight(&f, expected[i].weight);
        font_outline(&f, 1, &a, &o);
        FontBox b = outline_box(&o);
        check(near(b.x0, 100, 0.1f) && near(b.x1, 600 + expected[i].width, 0.1f)
                  && near(b.y1, 700, 0.1f),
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
            Outline o = {0};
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
        if (!use || !font_map(files.at[i], &data)) continue;
        if (data.len < 4u << 20) damage_font(data.ptr, data.len, 150);
        font_unmap(data);
    }
    arena_release(&a);
}

// ---- coverage

static float covered(const u8 *mask, int count) {
    int sum = 0;
    for (int i = 0; i < count; i++)
        sum += mask[i];
    return (float)sum / 255;
}

static void test_coverage(void) {
    Arena a = {0};
    Raster r;
    u8 mask[32 * 32];
    raster_start(&r, &a, 4, 4); // a box whose edges lie between the pixels
    raster_move(&r, 0.5f, 1);
    raster_line(&r, 3.25f, 1);
    raster_line(&r, 3.25f, 2.5f);
    raster_line(&r, 0.5f, 2.5f);
    raster_finish(&r, FILL_NONZERO, mask);
    static const u8 box[16] = {0, 0, 0, 0, 128, 255, 255, 64, 64, 128, 128, 32, 0, 0, 0, 0};
    bool same = true;
    for (int i = 0; i < 16; i++)
        same &= abs(mask[i] - box[i]) <= 1;
    check(same, "coverage of a box between pixels");

    raster_start(&r, &a, 8, 8); // half of a square
    raster_move(&r, 0, 0);
    raster_line(&r, 8, 8);
    raster_line(&r, 0, 8);
    raster_finish(&r, FILL_NONZERO, mask);
    check(near(covered(mask, 64), 32, 0.1f) && abs(mask[0] - 128) <= 1 && mask[7] == 0
              && mask[56] == 255,
          "coverage of a triangle");

    static const char
        circle[] = "M16 4a12 12 0 1 1 0 24a12 12 0 1 1 0-24z",
        ring[] = "M16 4a12 12 0 1 1 0 24a12 12 0 1 1 0-24zM16 10a6 6 0 1 0 0 12a6 6 0 1 0 0-12z";
    raster_start(&r, &a, 32,
                 32); // curves become short lines, which cut off about a fiftieth of a pixel
    raster_svg_path(&r, circle, 1, 0, 0);
    raster_finish(&r, FILL_NONZERO, mask);
    check(near(covered(mask, 1024), 144 * 3.14159f, 2), "area of a circle");
    raster_start(&r, &a, 32, 32);
    raster_svg_path(&r, ring, 1, 0, 0);
    raster_finish(&r, FILL_EVENODD, mask);
    check(near(covered(mask, 1024), 108 * 3.14159f, 2) && mask[16 * 32 + 16] == 0,
          "area of a ring");

    raster_start(&r, &a, 8, 8); // reaches out of the picture on all sides
    raster_move(&r, -100, -50);
    raster_line(&r, 200, -50);
    raster_line(&r, 200, 90);
    raster_line(&r, -100, 90);
    raster_finish(&r, FILL_NONZERO, mask);
    check(covered(mask, 64) == 64, "a shape larger than the picture");
    arena_release(&a);
}

static void test_damaged_paths(void) {
    static const char *const paths[] = {"",
                                        "M",
                                        "M1",
                                        "Z",
                                        "L1 1",
                                        "M1 1L",
                                        "M1 1a",
                                        "M1 1a0 0 0 0 0 0 0",
                                        "M1 1a1 1 0 2 1 5 5",
                                        "M1e30 1L-1e30 5z",
                                        "M1 1C1 1 1",
                                        "M..5.5L3-4e",
                                        "M1 1a5 5 0 01 3 3z",
                                        "x",
                                        "M1 1 2 2 3 3h4v5H1V1z",
                                        "M1 1h4v4z6"};
    Arena a = {0};
    Raster r;
    u8 mask[256];
    for (size_t i = 0; i < COUNT(paths); i++) {
        raster_start(&r, &a, 16, 16);
        raster_svg_path(&r, paths[i], 1, 0, 0);
        raster_finish(&r, FILL_NONZERO, mask);
    }
    arena_release(&a);
}

// ---- the renderer

enum { WIDTH = 333, HEIGHT = 270 }; // not a multiple of the tile size
static u32 updated[WIDTH * HEIGHT], complete[WIDTH * HEIGHT];

static void test_boxes(void) {
    static u32 p[16 * 16];
    size_t count;
    Canvas *c = canvas_new();
    draw_begin(c, 16, 16);
    draw_box(c, (Rect){0, 0, 16, 16}, (BoxPaint){.fill = 0xff102030});
    draw_clip(c, (Rect){2, 2, 8, 8});
    draw_clip(c, (Rect){4, 0, 20, 6});
    draw_box(c, (Rect){-5, -5, 100, 100}, (BoxPaint){.fill = 0xffffffff});
    draw_unclip(c);
    draw_unclip(c);
    draw_box(c, (Rect){10, 10, 6, 6},
             (BoxPaint){.fill = 0xff00ff00, .border = 0xffff0000, .border_width = 2});
    draw_box(c, (Rect){0, 12, 4, 4}, (BoxPaint){.fill = 0x80ffffff});
    draw_end(c, p, 16, true, &count);
    bool clipped = true;
    for (int y = 0; y < 10; y++) {
        for (int x = 0; x < 16; x++)
            clipped &= p[y * 16 + x]
                       == (rect_contains((Rect){4, 2, 6, 4}, x, y) ? 0xffffffff : 0xff102030);
    }
    check(count == 1 && clipped, "nested clips");
    check(p[10 * 16 + 10] == 0xffff0000 && p[11 * 16 + 14] == 0xffff0000
              && p[12 * 16 + 12] == 0xff00ff00,
          "border and fill");
    check(p[13 * 16 + 1] == 0xff889098, "a half transparent box");

    draw_begin(c, 16, 16);
    draw_box(c, (Rect){0, 0, 16, 16}, (BoxPaint){.fill = 0xff000000});
    draw_box(c, (Rect){0, 0, 16, 16}, (BoxPaint){.fill = 0xffffffff, .radius = 100});
    draw_end(c, p, 16, false, &count);
    float sum = 0;
    bool symmetric = true;
    for (int i = 0; i < 256; i++) {
        sum += (float)(p[i] & 255) / 255;
        symmetric &= p[i] == p[255 - i] && p[i] == p[i % 16 * 16 + i / 16];
    }
    check(near(sum, 64 * 3.14159f, 1) && symmetric, "a box with round ends is a circle");
    canvas_free(c);
}

typedef struct {
    int kind;
    Rect at;
    Color color;
    int detail;
} Thing;

static Thing random_thing(void) {
    static const Color colors[] = {0xffe0def4, 0xff191724, 0x80c4a7e7,
                                   0x20ffffff, 0xffeb6f92, 0x1a000000};
    return (Thing){(int)random_below(6),
                   {(int)random_below(WIDTH + 40) - 20, (int)random_below(HEIGHT + 40) - 20,
                    1 + (int)random_below(150), 1 + (int)random_below(90)},
                   colors[random_below(COUNT(colors))],
                   (int)random_below(24)};
}
static void draw_thing(Canvas *c, const Thing *t) {
    static const char *const words[] = {"Brightness", "Gyÿ, fjord!", "72", "Настройки", "設定"};
    Color border = t->detail & 1 ? 0xff524f67 : 0x60ff8000;
    switch (t->kind) {
    case 0: draw_shadow(c, t->at, (float)t->detail, t->color); break;
    case 1:
        draw_icon(c, (Icon)(1 + t->detail % (ICON_COUNT - 1)), t->at.x, t->at.y, 8 + t->detail,
                  t->color);
        break;
    case 2:
    case 3: {
        const TextLine *line = text_shape(words[t->detail % COUNT(words)],
                                          (Weight)(t->detail % WEIGHT_COUNT),
                                          11 + (float)t->detail * 0.75f);
        draw_text(c, line, t->detail % 2, line->count, (float)t->at.x + (float)t->at.w * 0.13f,
                  t->at.y, t->color);
        break;
    }
    default: draw_box(c, t->at, (BoxPaint){t->color, border, t->detail % 4, (float)t->detail});
    }
}
static void draw_things(Canvas *c, const Thing *things, int count) {
    draw_begin(c, WIDTH, HEIGHT);
    draw_box(c, (Rect){0, 0, WIDTH, HEIGHT}, (BoxPaint){.fill = 0xff232136});
    for (int i = 0; i < count; i++) {
        bool clip = i % 5 == 3;
        if (clip) draw_clip(c, (Rect){things[i].at.y, things[i].at.x, 90, 60});
        draw_thing(c, &things[i]);
        if (clip) draw_unclip(c);
    }
}

// Two canvases draw the same frames: one only what changed, the other everything. The pictures must
// stay equal.
static void test_updates(int frames, bool subpixel) {
    enum { THINGS = 24 };
    Thing things[THINGS];
    Canvas *part = canvas_new(), *all = canvas_new();
    size_t count, few = 0;
    bool same = true, inside = true;
    text_set_subpixel(subpixel);
    for (int i = 0; i < THINGS; i++)
        things[i] = random_thing();
    for (int frame = 0; frame < frames && same; frame++) {
        for (u32 i = random_below(3); i--;)
            things[random_below(THINGS)] = random_thing();
        draw_things(part, things, THINGS);
        const Rect *r = draw_end(part, updated, WIDTH, false, &count);
        few += count == 0;
        for (size_t i = 0; i < count; i++) {
            Rect kept = rect_intersect(r[i], (Rect){0, 0, WIDTH, HEIGHT});
            inside &= kept.w == r[i].w && kept.h == r[i].h && kept.w > 0 && kept.h > 0;
        }
        draw_things(all, things, THINGS);
        draw_end(all, complete, WIDTH, true, &count);
        same = !memcmp(updated, complete, sizeof updated);
        text_end_frame();
    }
    check(same, "drawing only what changed gives the same picture as drawing everything");
    check(inside, "changed areas lie inside the window");
    check(few > 0, "a frame like the last one changes nothing");
    canvas_free(part);
    canvas_free(all);
}

// ---- lines of text

static void test_text(void) {
    const TextLine *t = text_shape("Hello wide world", WEIGHT_REGULAR, 16);
    check(t->count == 16 && t->width > 60 && t->width < 200, "a shaped line");
    check(text_shape("Hello wide world", WEIGHT_REGULAR, 16) == t, "the same line is shaped once");
    bool back = true;
    for (u32 i = 0; i <= t->bytes; i++)
        back &= text_byte_at(t, text_caret_x(t, i)) == i;
    check(back, "from a place in the text to pixels and back");
    check(text_byte_at(t, -50) == 0 && text_byte_at(t, 5000) == t->bytes, "places beside the line");

    TextPiece first = text_wrap(t, 0, text_caret_x(t, 10) + 1);
    check(first.start == 0 && first.end == 10 && first.next == 11,
          "a line breaks at a space, which is not drawn");
    int pieces = 0;
    for (int at = 0; at < t->count && pieces < 100; pieces++)
        at = text_wrap(t, at, 1).next;
    check(pieces >= 3 && pieces <= 16, "wrapping ends even when nothing fits");

    const TextLine *accents = text_shape("é日本", WEIGHT_REGULAR, 16);
    check(accents->bytes == 8 && text_byte_at(accents, text_caret_x(accents, 2)) == 2,
          "characters of several bytes");
    check(text_shape("", WEIGHT_REGULAR, 16)->count == 0, "an empty line");
    text_shape("\xff\xc3(\xe6", WEIGHT_REGULAR, 16); // broken UTF-8 must do no harm
    static char broken[100000];
    memset(broken, 0x80, sizeof broken - 1);
    check(text_shape(broken, WEIGHT_REGULAR, 16)->count == sizeof broken - 1,
          "every broken byte is a character");
    text_end_frame();
}

int main(int argc, char **argv) {
    int scale = argc > 1 ? atoi(argv[1]) : 1; // more rounds: draw 20
    for (int kind = FONT_PLAIN; kind <= FONT_VARIABLE; kind++)
        test_font_values((FontKind)kind);
    test_variable_font();
    for (int i = 0; i < scale; i++)
        test_damaged_fonts();
    test_coverage();
    test_damaged_paths();
    test_boxes();
    Err err;
    if (text_start(&err)) {
        test_text();
        test_updates(300 * scale, false);
        test_updates(100 * scale, true);
        text_stop();
    } else {
        printf("no fonts on this system: text was not tested (%s)\n", err.msg);
    }
    if (!failures) printf("draw: all passed\n");
    return failures != 0;
}
