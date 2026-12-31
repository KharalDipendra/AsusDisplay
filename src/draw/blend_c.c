// The rows of blend.h in plain C, for processors without a version in assembly, and for
// tests/blend.c to compare that one with.
#include "blend.h"
#ifndef BLEND_WITH_ASSEMBLY

void fill_row(u32 *row, int count, u32 solid) {
    for (int i = 0; i < count; i++)
        row[i] = solid;
}

void tint_row(u32 *row, int count, u32 solid, u32 alpha) {
    for (int i = 0; i < count; i++)
        row[i] = mix(solid, row[i], alpha);
}

void mask_row(u32 *row, int count, u32 solid, const u8 *cover) {
    for (int i = 0; i < count; i++)
        if (cover[i]) row[i] = mix(solid, row[i], cover[i]);
}

void mask_row_two(u32 *row, int count, u32 a, const u8 *a_cover, u32 b, const u8 *b_cover) {
    for (int i = 0; i < count; i++)
        if (a_cover[i] | b_cover[i]) row[i] = mix_two(a, a_cover[i], b, b_cover[i], row[i]);
}

void glyph_row(u32 *row, int count, u32 solid, const u8 *cover, const u8 table[256]) {
    for (int i = 0; i < count; i++)
        if (cover[i]) row[i] = mix(solid, row[i], table[cover[i]]);
}

void stripe_row(u32 *row, int count, u32 solid, const u8 *cover, const u8 table[3][256]) {
    for (int i = 0; i < count; i++, cover += 3) {
        u32 alphas = stripe_alphas(cover, table);
        if (alphas) row[i] = mix_stripes(solid, row[i], alphas);
    }
}
#endif
