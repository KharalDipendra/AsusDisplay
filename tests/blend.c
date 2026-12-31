// Compares the rows of blend.h that the program uses with those in plain C, which are included here
// under names of their own: every pixel has to be the same, and nothing beside the row may change.
#include "check.h"
#include "draw/blend.h"
#include <string.h>

// blend.h has been read, so its declarations have to be repeated for the new names.
#define fill_row plain_fill_row
#define tint_row plain_tint_row
#define mask_row plain_mask_row
#define mask_row_two plain_mask_row_two
#define glyph_row plain_glyph_row
#define stripe_row plain_stripe_row
void fill_row(u32 *row, int count, u32 solid);
void tint_row(u32 *row, int count, u32 solid, u32 alpha);
void mask_row(u32 *row, int count, u32 solid, const u8 *cover);
void mask_row_two(u32 *row, int count, u32 a, const u8 *a_cover, u32 b, const u8 *b_cover);
void glyph_row(u32 *row, int count, u32 solid, const u8 *cover, const u8 table[256]);
void stripe_row(u32 *row, int count, u32 solid, const u8 *cover, const u8 table[3][256]);
#undef BLEND_WITH_ASSEMBLY
#include "../src/draw/blend_c.c"
#undef fill_row
#undef tint_row
#undef mask_row
#undef mask_row_two
#undef glyph_row
#undef stripe_row

enum { LONGEST = 70, MARGIN = 4, ROOM = MARGIN + LONGEST + MARGIN };

// ---- what goes in

// Covers and channels are often all or nothing in real pictures, and those are the edges of the
// arithmetic too.
static u8 random_byte(void) {
    static const u8 EDGES[] = {0, 0, 0, 255, 255, 1, 127, 128, 254};
    u32 pick = random_below(2 * COUNT(EDGES));
    return pick < COUNT(EDGES) ? EDGES[pick] : (u8)random_below(256);
}
static u32 random_pixel(void) {
    return (u32)random_byte() << 24 | (u32)random_byte() << 16 | (u32)random_byte() << 8
           | random_byte();
}

typedef struct {
    u32 row[ROOM];
    u32 a, b;
    u32 alpha;
    // Longer than the row, so that it can start anywhere.
    u8 cover[3 * ROOM], other[ROOM];
    u8 table[3][256];
} Input;

static void fill_input(Input *in) {
    for (int i = 0; i < ROOM; i++)
        in->row[i] = random_pixel();
    in->a = random_pixel() | FULL_ALPHA;
    in->b = random_pixel() | FULL_ALPHA;
    in->alpha = random_byte();
    // Some rows are empty for the most part.
    bool sparse = random_below(4) == 0;
    for (int i = 0; i < 3 * ROOM; i++)
        in->cover[i] = sparse && random_below(8) ? 0 : random_byte();
    for (int i = 0; i < ROOM; i++) {
        u8 other = random_byte();
        in->other[i] = (u8)MIN(other, 255 - in->cover[i]); // together at most 255
    }
    for (int channel = 0; channel < 3; channel++)
        for (int i = 1; i < 256; i++) // nothing stays nothing
            in->table[channel][i] = random_byte();
}

// ---- comparing

typedef enum { FILL, TINT, MASK, MASK_TWO, GLYPH, STRIPE, ROW_COUNT } RowKind;
static const char *const NAMES[ROW_COUNT] = {"fill_row",     "tint_row",  "mask_row",
                                             "mask_row_two", "glyph_row", "stripe_row"};

// `shift` moves the bytes beside the row, which need not be aligned in the same way as the row.
static void run(RowKind kind, bool plain, const Input *in, u32 *row, int count, int shift) {
    const u8 *cover = in->cover + shift, *other = in->other + shift;
#define RUN(name, ...) \
    (plain ? plain_##name(row, count, __VA_ARGS__) : name(row, count, __VA_ARGS__))
    switch (kind) {
    case FILL: RUN(fill_row, in->a); break;
    case TINT: RUN(tint_row, in->a, in->alpha); break;
    case MASK: RUN(mask_row, in->a, cover); break;
    case MASK_TWO: RUN(mask_row_two, in->a, cover, in->b, other); break;
    case GLYPH: RUN(glyph_row, in->a, cover, in->table[0]); break;
    case STRIPE: RUN(stripe_row, in->a, cover, in->table); break;
    case ROW_COUNT: break;
    }
#undef RUN
}

static void compare(RowKind kind, const Input *in, int start, int count, int shift) {
    u32 plain[ROOM], used[ROOM];
    memcpy(plain, in->row, sizeof plain);
    memcpy(used, in->row, sizeof used);
    run(kind, true, in, plain + start, count, shift);
    run(kind, false, in, used + start, count, shift);
    if (memcmp(plain, used, sizeof plain) == 0
        && memcmp(used, in->row, (size_t)start * sizeof(u32)) == 0
        && memcmp(used + start + count, in->row + start + count,
                  (size_t)(ROOM - start - count) * sizeof(u32))
               == 0)
        return;
    failures++;
    printf("%s differs: start %d, %d pixels, cover from byte %d\n", NAMES[kind], start, count,
           shift);
}

// Every length at every place in 16 bytes, and with the covers at every place too.
static void test_random_rows(void) {
    enum { ROUNDS = 40 };
    static Input in;
    for (int round = 0; round < ROUNDS; round++)
        for (int count = 0; count <= LONGEST; count++)
            for (int start = 0; start < MARGIN; start++) {
                fill_input(&in);
                for (RowKind kind = 0; kind < ROW_COUNT; kind++)
                    compare(kind, &in, start, count, (round + count) % MARGIN);
            }
}

// Every alpha with every value of the pixel below, for a few colours.
static void test_all_values(void) {
    static const u32 COLORS[] = {0xff000000, 0xffffffff, 0xff01807f, 0xfffe0281};
    for (size_t i = 0; i < COUNT(COLORS); i++)
        for (u32 alpha = 0; alpha < 256; alpha++) {
            u32 plain[256], used[256];
            u8 cover[256];
            for (u32 v = 0; v < 256; v++)
                plain[v] = used[v] = v * 0x01010101;
            memset(cover, (int)alpha, sizeof cover);
            plain_mask_row(plain, 256, COLORS[i], cover);
            mask_row(used, 256, COLORS[i], cover);
            CHECK(memcmp(plain, used, sizeof plain) == 0);
            for (u32 v = 0; v < 256; v++) {
                u32 sum = (COLORS[i] & 255) * alpha + v * (255 - alpha);
                CHECK((used[v] & 255) == (sum + 127) / 255);
            }
        }
}

int main(void) {
    test_random_rows();
    test_all_values();
    return failures != 0;
}
