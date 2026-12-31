// Laying colours over a row of the picture. All of it is rounded the same way, with whole numbers:
// the pixels are the same on every processor. Pixels are 0xAARRGGBB, and the colours have to be
// opaque; how much of them to show is said beside them, from 0 to 255.
#pragma once
#include "base/types.h"

#define FULL_ALPHA 0xff000000u

// Which of blend_x86.c and blend_c.c has the rows. -DNO_ASSEMBLY gives the C ones everywhere.
#if defined __x86_64__ && !defined NO_ASSEMBLY
#define BLEND_WITH_ASSEMBLY
#endif

// a * b / 255, rounded.
static inline u32 scale255(u32 a, u32 b) {
    u32 product = a * b + 128;
    return (product + (product >> 8)) >> 8;
}

// Two 8-bit channels in one word, 16 bits apart, each divided by 255.
static inline u32 divide_pair(u32 sum) {
    sum += 0x00800080;
    return (sum + (sum >> 8 & 0x00ff00ff)) >> 8 & 0x00ff00ff;
}

// `solid` over a pixel.
static inline u32 mix(u32 solid, u32 under, u32 alpha) {
    const u32 pair = 0x00ff00ff, rest = 255 - alpha;
    u32 even = (solid & pair) * alpha + (under & pair) * rest;
    u32 odd = (solid >> 8 & pair) * alpha + (under >> 8 & pair) * rest;
    return divide_pair(even) | divide_pair(odd) << 8;
}

// Two colours beside each other in one pixel. Both alphas together are at most 255.
static inline u32 mix_two(u32 a, u32 a_alpha, u32 b, u32 b_alpha, u32 under) {
    const u32 pair = 0x00ff00ff, rest = 255 - a_alpha - b_alpha;
    u32 even = (a & pair) * a_alpha + (b & pair) * b_alpha + (under & pair) * rest;
    u32 odd = (a >> 8 & pair) * a_alpha + (b >> 8 & pair) * b_alpha + (under >> 8 & pair) * rest;
    return divide_pair(even) | divide_pair(odd) << 8;
}

static inline u32 mix_stripe(u32 solid, u32 under, u32 alphas, int shift) {
    u32 alpha = alphas >> shift & 255;
    u32 sum = scale255(solid >> shift & 255, alpha) + scale255(under >> shift & 255, 255 - alpha);
    return sum << shift;
}

// Red, green and blue each with an alpha of their own, in the places that they have in a pixel. The
// two parts of a sum are rounded one by one here.
static inline u32 mix_stripes(u32 solid, u32 under, u32 alphas) {
    return FULL_ALPHA | mix_stripe(solid, under, alphas, 16) | mix_stripe(solid, under, alphas, 8)
           | mix_stripe(solid, under, alphas, 0);
}

// What `cover` says about the three stripes of a pixel, as alphas for mix_stripes(). A pixel that
// the letter touches also becomes opaque.
static inline u32 stripe_alphas(const u8 cover[3], const u8 table[3][256]) {
    if (!(cover[0] | cover[1] | cover[2])) return 0;
    return FULL_ALPHA | (u32)table[0][cover[0]] << 16 | (u32)table[1][cover[1]] << 8
           | table[2][cover[2]];
}

void fill_row(u32 *row, int count, u32 solid);
void tint_row(u32 *row, int count, u32 solid, u32 alpha);
// `cover` has the alpha of every pixel.
void mask_row(u32 *row, int count, u32 solid, const u8 *cover);
void mask_row_two(u32 *row, int count, u32 a, const u8 *a_cover, u32 b, const u8 *b_cover);
// `table` turns what `cover` says into the alpha. Its first entry has to be 0.
void glyph_row(u32 *row, int count, u32 solid, const u8 *cover, const u8 table[256]);
// Three bytes in `cover` for each pixel, and a table for each of them: red, green and blue.
void stripe_row(u32 *row, int count, u32 solid, const u8 *cover, const u8 table[3][256]);
