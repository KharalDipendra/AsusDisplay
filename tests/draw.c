// The shape rasteriser, the renderer and lines of text. Needs no window. The last two use whatever
// fonts the system has.
#include "check.h"
#include "base/arena.h"
#include "base/error.h"
#include "base/utf8.h"
#include "draw/canvas.h"
#include "draw/path.h"
#include "draw/text_engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Arena g_arena;

static bool near(float a, float b, float within) {
    return fabsf(a - b) <= within;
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
    CHECK_CASE(same, "coverage of a box between pixels");

    raster_start(&r, &a, 8, 8); // half of a square
    raster_move(&r, 0, 0);
    raster_line(&r, 8, 8);
    raster_line(&r, 0, 8);
    raster_finish(&r, FILL_NONZERO, mask);
    CHECK_CASE(near(covered(mask, 64), 32, 0.1f) && abs(mask[0] - 128) <= 1 && mask[7] == 0
                   && mask[56] == 255,
               "coverage of a triangle");

    static const char
        circle[] = "M16 4a12 12 0 1 1 0 24a12 12 0 1 1 0-24z",
        ring[] = "M16 4a12 12 0 1 1 0 24a12 12 0 1 1 0-24zM16 10a6 6 0 1 0 0 12a6 6 0 1 0 0-12z";
    raster_start(&r, &a, 32,
                 32); // curves become short lines, which cut off about a fiftieth of a pixel
    raster_svg_path(&r, circle, 1, 0, 0);
    raster_finish(&r, FILL_NONZERO, mask);
    CHECK_CASE(near(covered(mask, 1024), 144 * 3.14159f, 2), "area of a circle");
    raster_start(&r, &a, 32, 32);
    raster_svg_path(&r, ring, 1, 0, 0);
    raster_finish(&r, FILL_EVENODD, mask);
    CHECK_CASE(near(covered(mask, 1024), 108 * 3.14159f, 2) && mask[16 * 32 + 16] == 0,
               "area of a ring");

    raster_start(&r, &a, 8, 8); // reaches out of the picture on all sides
    raster_move(&r, -100, -50);
    raster_line(&r, 200, -50);
    raster_line(&r, 200, 90);
    raster_line(&r, -100, 90);
    raster_finish(&r, FILL_NONZERO, mask);
    CHECK_CASE(covered(mask, 64) == 64, "a shape larger than the picture");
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

static void test_boxes(TextEngine *engine) {
    static u32 p[16 * 16];
    Canvas *c = canvas_new(engine);
    canvas_begin(c, 16, 16);
    draw_box(c, (Rect){0, 0, 16, 16}, (BoxPaint){.fill = 0xff102030});
    canvas_clip(c, (Rect){2, 2, 8, 8});
    canvas_clip(c, (Rect){4, 0, 20, 6});
    draw_box(c, (Rect){-5, -5, 100, 100}, (BoxPaint){.fill = 0xffffffff});
    canvas_unclip(c);
    canvas_unclip(c);
    draw_box(c, (Rect){10, 10, 6, 6},
             (BoxPaint){.fill = 0xff00ff00, .border = 0xffff0000, .border_width = 2});
    draw_box(c, (Rect){0, 12, 4, 4}, (BoxPaint){.fill = 0x80ffffff});
    size_t count = canvas_finish(c, (Picture){p, 16}, true).count;
    bool clipped = true;
    for (int y = 0; y < 10; y++) {
        for (int x = 0; x < 16; x++)
            clipped &= p[y * 16 + x]
                       == (rect_contains((Rect){4, 2, 6, 4}, x, y) ? 0xffffffff : 0xff102030);
    }
    CHECK_CASE(count == 1 && clipped, "nested clips");
    CHECK_CASE(p[10 * 16 + 10] == 0xffff0000 && p[11 * 16 + 14] == 0xffff0000
                   && p[12 * 16 + 12] == 0xff00ff00,
               "border and fill");
    CHECK_CASE(p[13 * 16 + 1] == 0xff889098, "a half transparent box");

    canvas_begin(c, 16, 16);
    draw_box(c, (Rect){0, 0, 16, 16}, (BoxPaint){.fill = 0xff000000});
    draw_box(c, (Rect){0, 0, 16, 16}, (BoxPaint){.fill = 0xffffffff, .radius = 100});
    canvas_finish(c, (Picture){p, 16}, false);
    float sum = 0;
    bool symmetric = true;
    for (int i = 0; i < 256; i++) {
        sum += (float)(p[i] & 255) / 255;
        symmetric &= p[i] == p[255 - i] && p[i] == p[i % 16 * 16 + i / 16];
    }
    CHECK_CASE(near(sum, 64 * 3.14159f, 1) && symmetric, "a box with round ends is a circle");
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
static void draw_thing(Canvas *c, TextEngine *engine, const Thing *t) {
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
        const TextLine *line = text_shape(engine, words[t->detail % COUNT(words)],
                                          (Weight)(t->detail % WEIGHT_COUNT),
                                          11 + (float)t->detail * 0.75f);
        draw_text(c, line, t->detail % 2, line->count, (float)t->at.x + (float)t->at.w * 0.13f,
                  t->at.y, t->color);
        break;
    }
    default: draw_box(c, t->at, (BoxPaint){t->color, border, t->detail % 4, (float)t->detail});
    }
}
static void draw_things(Canvas *c, TextEngine *engine, const Thing *things, int count) {
    canvas_begin(c, WIDTH, HEIGHT);
    draw_box(c, (Rect){0, 0, WIDTH, HEIGHT}, (BoxPaint){.fill = 0xff232136});
    for (int i = 0; i < count; i++) {
        bool clip = i % 5 == 3;
        if (clip) canvas_clip(c, (Rect){things[i].at.y, things[i].at.x, 90, 60});
        draw_thing(c, engine, &things[i]);
        if (clip) canvas_unclip(c);
    }
}

// Two canvases draw the same frames: one only what changed, the other everything. The pictures must
// stay equal.
static void test_updates(TextEngine *engine, int frames, bool subpixel) {
    enum { THINGS = 24 };
    Thing things[THINGS];
    Canvas *part = canvas_new(engine), *all = canvas_new(engine);
    size_t few = 0;
    bool same = true, inside = true;
    text_set_subpixel(engine, subpixel);
    for (int i = 0; i < THINGS; i++)
        things[i] = random_thing();
    for (int frame = 0; frame < frames && same; frame++) {
        for (u32 i = random_below(3); i--;)
            things[random_below(THINGS)] = random_thing();
        draw_things(part, engine, things, THINGS);
        RectList changed = canvas_finish(part, (Picture){updated, WIDTH}, false);
        few += changed.count == 0;
        for (size_t i = 0; i < changed.count; i++) {
            Rect r = changed.at[i], kept = rect_intersect(r, (Rect){0, 0, WIDTH, HEIGHT});
            inside &= kept.w == r.w && kept.h == r.h && kept.w > 0 && kept.h > 0;
        }
        draw_things(all, engine, things, THINGS);
        canvas_finish(all, (Picture){complete, WIDTH}, true);
        same = !memcmp(updated, complete, sizeof updated);
        text_end_frame(engine);
    }
    CHECK_CASE(same, "drawing only what changed gives the same picture as drawing everything");
    CHECK_CASE(inside, "changed areas lie inside the window");
    CHECK_CASE(few > 0, "a frame like the last one changes nothing");
    canvas_free(part);
    canvas_free(all);
}

// ---- lines of text

static void test_text(TextEngine *engine) {
    const TextLine *t = text_shape(engine, "Hello wide world", WEIGHT_REGULAR, 16);
    CHECK_CASE(t->count == 16 && t->width > 60 && t->width < 200, "a shaped line");
    CHECK_CASE(text_shape(engine, "Hello wide world", WEIGHT_REGULAR, 16) == t,
               "the same line is shaped once");
    bool back = true;
    for (u32 i = 0; i <= t->bytes; i++)
        back &= text_byte_at(t, text_caret_x(t, i)) == i;
    CHECK_CASE(back, "from a place in the text to pixels and back");
    CHECK_CASE(text_byte_at(t, -50) == 0 && text_byte_at(t, 5000) == t->bytes,
               "places beside the line");

    TextPiece first = text_wrap(t, 0, text_caret_x(t, 10) + 1);
    CHECK_CASE(first.start == 0 && first.end == 10 && first.next == 11,
               "a line breaks at a space, which is not drawn");
    int pieces = 0;
    for (int at = 0; at < t->count && pieces < 100; pieces++)
        at = text_wrap(t, at, 1).next;
    CHECK_CASE(pieces >= 3 && pieces <= 16, "wrapping ends even when nothing fits");

    const TextLine *accents = text_shape(engine, "é日本", WEIGHT_REGULAR, 16);
    CHECK_CASE(accents->bytes == 8 && text_byte_at(accents, text_caret_x(accents, 2)) == 2,
               "characters of several bytes");
    CHECK_CASE(text_shape(engine, "", WEIGHT_REGULAR, 16)->count == 0, "an empty line");
    text_shape(engine, "\xff\xc3(\xe6", WEIGHT_REGULAR, 16); // broken UTF-8 must do no harm
    static char broken[100000];
    memset(broken, 0x80, sizeof broken - 1);
    CHECK_CASE(text_shape(engine, broken, WEIGHT_REGULAR, 16)->count == sizeof broken - 1,
               "every broken byte is a character");
    text_end_frame(engine);
}

// ---- characters that none of the usual fonts has

static bool any_font_has(const FontSet *fonts, u32 codepoint) {
    for (size_t i = 0; i < fonts->paths.len; i++) {
        Face face;
        if (!face_open(&face, fonts->paths.at[i], 0)) continue;
        bool has = !face.font.italic && font_glyph(&face.font, codepoint);
        face_close(&face);
        if (has) return true;
    }
    return false;
}

// One line in many scripts. The fonts are searched after the frame, a piece at a time.
static void test_wide_search(TextEngine *engine) {
    enum { SCRIPTS = 100, FIRST = 0x0700, STEP = 0x20 }; // from Syriac to Ethiopic
    const FontSet *fonts = &engine->fonts;
    char text[SCRIPTS * 3 + 8];
    size_t bytes = 0;
    for (u32 i = 0; i < SCRIPTS; i++)
        bytes += (size_t)utf8_put(text + bytes, FIRST + i * STEP);
    bytes += (size_t)utf8_put(text + bytes, 0x10fffd); // not a character
    text[bytes] = 0;

    // Earlier text may already have started a search, which depends on the fonts of the computer.
    size_t reached = fonts->search.next;
    text_shape(engine, text, WEIGHT_REGULAR, 16);
    CHECK_CASE(fonts->search.next == reached, "nothing is searched while a line is made");
    int frames = 0;
    for (; text_end_frame(engine) && frames < 100000; frames++)
        text_shape(engine, text, WEIGHT_REGULAR, 16);
    CHECK_CASE(frames < 100000, "the search ends");

    const TextLine *line = text_shape(engine, text, WEIGHT_REGULAR, 16);
    for (int i = 0; i < SCRIPTS; i++) {
        u32 codepoint = FIRST + (u32)i * STEP;
        bool found = line->glyphs[i].index != 0;
        CHECK_CASE(found == any_font_has(fonts, codepoint) || fonts->count == MAX_FACES,
                   str_fmt(&g_arena, "U+%04X", codepoint));
    }
    text_shape(engine, str_fmt(&g_arena, "%s again", text), WEIGHT_REGULAR, 16);
    CHECK_CASE(!text_end_frame(engine), "no font is asked twice for the same character");
}

// Two engines have settings, fonts and memories of their own.
static void test_two_engines(TextEngine *first) {
    TextEngine *second = text_engine_new(NULL);
    CHECK_CASE(second != NULL, "a second engine");
    if (!second) return;
    text_set_subpixel(first, true);
    text_set_subpixel(second, false);
    CHECK_CASE(text_subpixel(first) && !text_subpixel(second), "each engine smooths its own way");
    const TextLine *line = text_shape(first, "Hi", WEIGHT_REGULAR, 16);
    const TextLine *other = text_shape(second, "Hi", WEIGHT_REGULAR, 16);
    CHECK_CASE(line != other && line->width == other->width, "the same line from both");
    text_engine_free(second);
    CHECK_CASE(line->count == 2, "one goes on without the other");
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 1; // more of them: draw 20
    Err err;
    test_coverage();
    test_damaged_paths();
    TextEngine *engine = text_engine_new(&err);
    if (!engine) {
        printf("no fonts on this system: the renderer was not tested (%s)\n", err.msg);
        return failures != 0;
    }
    test_boxes(engine);
    test_text(engine);
    test_wide_search(engine);
    test_updates(engine, 300 * rounds, false);
    test_updates(engine, 100 * rounds, true);
    test_two_engines(engine);
    text_engine_free(engine);
    arena_release(&g_arena);
    if (!failures) printf("draw: all passed\n");
    return failures != 0;
}
