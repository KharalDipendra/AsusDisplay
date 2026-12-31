// The rows of blend.h in assembly, four pixels at a time with SSE2, which every 64-bit x86
// processor has. Each piece of assembly is straight-line code on registers that the compiler picks;
// loops and the odd pixels at the end are C. blend_c.c gives exactly the same pixels.
#include "blend.h"
#ifdef BLEND_WITH_ASSEMBLY
#include <string.h>

typedef u8 Pixels __attribute__((vector_size(16)));
typedef u16 Words __attribute__((vector_size(16)));

#define ALL_WORDS(n) ((Words){n, n, n, n, n, n, n, n})

static inline Pixels load(const u32 *from) {
    Pixels four;
    __asm__("movdqu %1, %0" : "=x"(four) : "m"(*(const u32(*)[4])from));
    return four;
}

static inline void store(u32 *to, Pixels four) {
    __asm__("movdqu %1, %0" : "=m"(*(u32(*)[4])to) : "x"(four));
}

// The four channels of a colour, twice.
static inline Words spread_color(u32 color) {
    Words out;
    __asm__("movd      %1, %0\n\t"
            "punpcklbw %2, %0\n\t"
            "punpcklqdq %0, %0"
            : "=&x"(out)
            : "r"(color), "x"((Words){0}));
    return out;
}

// solid * alpha + under * (255 - alpha), rounded, for eight channels: the half of `under` that the
// caller has unpacked. It is worked out as under * 255 + alpha * (solid - under), where the parts
// may overflow but the sum can't. Multiplying by 257 and taking the upper half divides by 255.
#define MIX_EIGHT(under, alpha, spare) \
    "movdqa  %[solid], " spare "\n\t"  \
    "psubw   " under ", " spare "\n\t" \
    "pmullw  " alpha ", " spare "\n\t" \
    "psubw   " under ", " spare "\n\t" \
    "psllw   $8, " under "\n\t"        \
    "paddw   %[half], " spare "\n\t"   \
    "paddw   " spare ", " under "\n\t" \
    "pmulhuw %[by257], " under "\n\t"

// `alphas` has a byte for each of the pixels.
static inline void mix_four(u32 *row, Words solid, u32 alphas) {
    Pixels low = load(row), high, low_alpha, high_alpha, spare;
    __asm__("movd       %[alphas], %[la]\n\t"
            "punpcklbw  %[zero], %[la]\n\t"
            "punpcklwd  %[la], %[la]\n\t"
            "pshufd     $0xfa, %[la], %[ha]\n\t"
            "pshufd     $0x50, %[la], %[la]\n\t"
            "movdqa     %[low], %[high]\n\t"
            "punpcklbw  %[zero], %[low]\n\t"
            "punpckhbw  %[zero], %[high]\n\t" MIX_EIGHT("%[low]", "%[la]", "%[spare]")
                MIX_EIGHT("%[high]", "%[ha]", "%[spare]") "packuswb %[high], %[low]"
            : [low] "+x"(low), [high] "=&x"(high), [la] "=&x"(low_alpha), [ha] "=&x"(high_alpha),
              [spare] "=&x"(spare)
            : [alphas] "r"(alphas), [solid] "x"(solid), [zero] "x"((Words){0}),
              [half] "x"(ALL_WORDS(128)), [by257] "x"(ALL_WORDS(257)));
    store(row, low);
}

static inline u32 four_bytes(const u8 *from) {
    u32 word;
    memcpy(&word, from, sizeof word);
    return word;
}

void fill_row(u32 *row, int count, u32 solid) {
    int i = 0;
    Pixels four;
    __asm__("movd %1, %0\n\tpshufd $0, %0, %0" : "=x"(four) : "r"(solid));
    for (; i + 4 <= count; i += 4)
        store(row + i, four);
    for (; i < count; i++)
        row[i] = solid;
}

void tint_row(u32 *row, int count, u32 solid, u32 alpha) {
    const Words color = spread_color(solid);
    int i = 0;
    for (; i + 4 <= count; i += 4)
        mix_four(row + i, color, alpha * 0x01010101);
    for (; i < count; i++)
        row[i] = mix(solid, row[i], alpha);
}

void mask_row(u32 *row, int count, u32 solid, const u8 *cover) {
    const Words color = spread_color(solid);
    int i = 0;
    for (; i + 4 <= count; i += 4) {
        u32 alphas = four_bytes(cover + i);
        if (alphas) mix_four(row + i, color, alphas);
    }
    for (; i < count; i++)
        if (cover[i]) row[i] = mix(solid, row[i], cover[i]);
}

void glyph_row(u32 *row, int count, u32 solid, const u8 *cover, const u8 table[256]) {
    const Words color = spread_color(solid);
    int i = 0;
    for (; i + 4 <= count; i += 4) {
        u32 covers = four_bytes(cover + i);
        if (!covers) continue;
        mix_four(row + i, color,
                 table[covers & 255] | (u32)table[covers >> 8 & 255] << 8
                     | (u32)table[covers >> 16 & 255] << 16 | (u32)table[covers >> 24] << 24);
    }
    for (; i < count; i++)
        if (cover[i]) row[i] = mix(solid, row[i], table[cover[i]]);
}

// a * a_alpha + b * b_alpha + under * (255 - a_alpha - b_alpha), rounded, for eight channels.
#define MIX_TWO_EIGHT(under, a_alpha, b_alpha, spare) \
    "movdqa  %[a], " spare "\n\t"                     \
    "psubw   " under ", " spare "\n\t"                \
    "pmullw  " a_alpha ", " spare "\n\t"              \
    "movdqa  %[b], " a_alpha "\n\t"                   \
    "psubw   " under ", " a_alpha "\n\t"              \
    "pmullw  " b_alpha ", " a_alpha "\n\t"            \
    "psubw   " under ", " spare "\n\t"                \
    "paddw   " a_alpha ", " spare "\n\t"              \
    "psllw   $8, " under "\n\t"                       \
    "paddw   %[half], " spare "\n\t"                  \
    "paddw   " spare ", " under "\n\t"                \
    "pmulhuw %[by257], " under "\n\t"

static inline void mix_two_four(u32 *row, Words a, u32 a_alphas, Words b, u32 b_alphas) {
    Pixels low = load(row), high, a_low, a_high, b_low, b_high, spare;
    __asm__("movd       %[a_alphas], %[al]\n\t"
            "movd       %[b_alphas], %[bl]\n\t"
            "punpcklbw  %[zero], %[al]\n\t"
            "punpcklbw  %[zero], %[bl]\n\t"
            "punpcklwd  %[al], %[al]\n\t"
            "punpcklwd  %[bl], %[bl]\n\t"
            "pshufd     $0xfa, %[al], %[ah]\n\t"
            "pshufd     $0xfa, %[bl], %[bh]\n\t"
            "pshufd     $0x50, %[al], %[al]\n\t"
            "pshufd     $0x50, %[bl], %[bl]\n\t"
            "movdqa     %[low], %[high]\n\t"
            "punpcklbw  %[zero], %[low]\n\t"
            "punpckhbw  %[zero], %[high]\n\t" MIX_TWO_EIGHT("%[low]", "%[al]", "%[bl]", "%[spare]")
                MIX_TWO_EIGHT("%[high]", "%[ah]", "%[bh]", "%[spare]") "packuswb   %[high], %[low]"
            : [low] "+x"(low), [high] "=&x"(high), [al] "=&x"(a_low), [ah] "=&x"(a_high),
              [bl] "=&x"(b_low), [bh] "=&x"(b_high), [spare] "=&x"(spare)
            : [a_alphas] "r"(a_alphas), [b_alphas] "r"(b_alphas), [a] "x"(a), [b] "x"(b),
              [zero] "x"((Words){0}), [half] "x"(ALL_WORDS(128)), [by257] "x"(ALL_WORDS(257)));
    store(row, low);
}

void mask_row_two(u32 *row, int count, u32 a, const u8 *a_cover, u32 b, const u8 *b_cover) {
    const Words a_color = spread_color(a), b_color = spread_color(b);
    int i = 0;
    for (; i + 4 <= count; i += 4) {
        u32 a_alphas = four_bytes(a_cover + i), b_alphas = four_bytes(b_cover + i);
        if (a_alphas | b_alphas) mix_two_four(row + i, a_color, a_alphas, b_color, b_alphas);
    }
    for (; i < count; i++)
        if (a_cover[i] | b_cover[i]) row[i] = mix_two(a, a_cover[i], b, b_cover[i], row[i]);
}

// Here solid * alpha and under * (255 - alpha) are rounded one by one.
#define MIX_STRIPES(under, alpha, spare) \
    "movdqa  %[solid], " spare "\n\t"    \
    "pmullw  " alpha ", " spare "\n\t"   \
    "pxor    %[all], " alpha "\n\t"      \
    "pmullw  " alpha ", " under "\n\t"   \
    "paddw   %[half], " spare "\n\t"     \
    "paddw   %[half], " under "\n\t"     \
    "pmulhuw %[by257], " spare "\n\t"    \
    "pmulhuw %[by257], " under "\n\t"    \
    "paddw   " spare ", " under "\n\t"

// The alphas of two pixels each.
static inline void mix_stripes_four(u32 *row, Words solid, u64 low_alphas, u64 high_alphas) {
    Pixels low = load(row), high, low_alpha, high_alpha, spare;
    __asm__(
        "movq       %[las], %[la]\n\t"
        "movq       %[has], %[ha]\n\t"
        "movdqa     %[low], %[high]\n\t"
        "punpcklbw  %[zero], %[la]\n\t"
        "punpcklbw  %[zero], %[ha]\n\t"
        "punpcklbw  %[zero], %[low]\n\t"
        "punpckhbw  %[zero], %[high]\n\t" MIX_STRIPES("%[low]", "%[la]", "%[spare]")
            MIX_STRIPES("%[high]", "%[ha]", "%[spare]") "packuswb   %[high], %[low]"
        : [low] "+x"(low), [high] "=&x"(high), [la] "=&x"(low_alpha), [ha] "=&x"(high_alpha),
          [spare] "=&x"(spare)
        : [las] "r"(low_alphas), [has] "r"(high_alphas), [solid] "x"(solid), [zero] "x"((Words){0}),
          [all] "x"(ALL_WORDS(255)), [half] "x"(ALL_WORDS(128)), [by257] "x"(ALL_WORDS(257)));
    store(row, low);
}

void stripe_row(u32 *row, int count, u32 solid, const u8 *cover, const u8 table[3][256]) {
    const Words color = spread_color(solid);
    int i = 0;
    for (; i + 4 <= count; i += 4, cover += 12) {
        u64 low = stripe_alphas(cover, table) | (u64)stripe_alphas(cover + 3, table) << 32;
        u64 high = stripe_alphas(cover + 6, table) | (u64)stripe_alphas(cover + 9, table) << 32;
        if (low | high) mix_stripes_four(row + i, color, low, high);
    }
    for (; i < count; i++, cover += 3) {
        u32 alphas = stripe_alphas(cover, table);
        if (alphas) row[i] = mix_stripes(solid, row[i], alphas);
    }
}
#endif
