// Two versions of the same steps: one in plain C, and one for processors that have instructions for
// them, which is about five times as fast.
#include "sha256.h"
#include <stdio.h>
#include <string.h>
#if defined __x86_64__
#include <cpuid.h>
#include <immintrin.h>
#define MAY_HAVE_SHA_INSTRUCTIONS 1
#define USES_SHA_INSTRUCTIONS __attribute__((target("sha,sse4.1,ssse3")))
#endif

static const u32 K[64] __attribute__((aligned(16))) = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static inline u32 ror(u32 x, int n) {
    return x >> n | x << (32 - n);
}

// The sixteen words of a block, stretched to one for each of the 64 rounds.
static void spread_block(u32 w[64], const u8 *p) {
    for (int i = 0; i < 16; i++, p += 4)
        w[i] = (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
    for (int i = 16; i < 64; i++) {
        u32 s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3;
        u32 s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10;
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
}

// The letters are those of the standard, FIPS 180-4.
static void add_blocks_plain(u32 state[8], const u8 *data, size_t count) {
    for (; count--; data += 64) {
        u32 w[64];
        spread_block(w, data);
        u32 a = state[0], b = state[1], c = state[2], d = state[3];
        u32 e = state[4], f = state[5], g = state[6], h = state[7];
        for (int i = 0; i < 64; i++) {
            u32 sum1 = ror(e, 6) ^ ror(e, 11) ^ ror(e, 25);
            u32 choice = (e & f) ^ (~e & g);
            u32 t1 = h + sum1 + choice + K[i] + w[i];
            u32 sum0 = ror(a, 2) ^ ror(a, 13) ^ ror(a, 22);
            u32 majority = (a & b) ^ (a & c) ^ (b & c);
            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + sum0 + majority;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
        state[5] += f;
        state[6] += g;
        state[7] += h;
    }
}

#if MAY_HAVE_SHA_INSTRUCTIONS
USES_SHA_INSTRUCTIONS
static void add_blocks_with_instructions(u32 state[8], const u8 *data, size_t count) {
    const __m128i swap = _mm_set_epi64x(0x0c0d0e0f08090a0bLL, 0x0405060700010203LL);
    // The instructions want the state as two halves in an order of their own: ABEF and CDGH.
    __m128i t = _mm_shuffle_epi32(_mm_loadu_si128((const __m128i *)state), 0xB1);
    __m128i cdgh = _mm_shuffle_epi32(_mm_loadu_si128((const __m128i *)(state + 4)), 0x1B);
    __m128i abef = _mm_alignr_epi8(t, cdgh, 8);
    cdgh = _mm_blend_epi16(cdgh, t, 0xF0);
    for (; count--; data += 64) {
        __m128i abef_before = abef, cdgh_before = cdgh, w[4];
        for (int i = 0; i < 4; i++)
            w[i] = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(data + i * 16)), swap);
        // Four rounds at a time.
        for (int r = 0; r < 16; r++) {
            __m128i m = w[r & 3];
            if (r >= 4) {
                m = _mm_sha256msg1_epu32(m, w[(r + 1) & 3]);
                m = _mm_add_epi32(m, _mm_alignr_epi8(w[(r + 3) & 3], w[(r + 2) & 3], 4));
                m = w[r & 3] = _mm_sha256msg2_epu32(m, w[(r + 3) & 3]);
            }
            __m128i k = _mm_add_epi32(m, _mm_load_si128((const __m128i *)(K + r * 4)));
            cdgh = _mm_sha256rnds2_epu32(cdgh, abef, k);
            abef = _mm_sha256rnds2_epu32(abef, cdgh, _mm_shuffle_epi32(k, 0x0E));
        }
        abef = _mm_add_epi32(abef, abef_before);
        cdgh = _mm_add_epi32(cdgh, cdgh_before);
    }
    t = _mm_shuffle_epi32(abef, 0x1B);
    cdgh = _mm_shuffle_epi32(cdgh, 0xB1);
    _mm_storeu_si128((__m128i *)state, _mm_blend_epi16(t, cdgh, 0xF0));
    _mm_storeu_si128((__m128i *)(state + 4), _mm_alignr_epi8(cdgh, t, 8));
}

static bool has_instructions(void) {
    u32 a, b, c, d;
    if (!__get_cpuid(1, &a, &b, &c, &d) || ~c & (bit_SSSE3 | bit_SSE4_1)) return false;
    return __get_cpuid_count(7, 0, &a, &b, &c, &d) && b & bit_SHA;
}
#else
static void add_blocks_with_instructions(u32 state[8], const u8 *data, size_t count) {
    add_blocks_plain(state, data, count);
}

static bool has_instructions(void) {
    return false;
}
#endif

static void add_blocks(Sha256 *h, const u8 *data, size_t count) {
    if (h->use_instructions)
        add_blocks_with_instructions(h->state, data, count);
    else
        add_blocks_plain(h->state, data, count);
}

void sha256_init(Sha256 *h) {
    *h = (Sha256){
        .state = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c,
                  0x1f83d9ab, 0x5be0cd19},
        .use_instructions = has_instructions(),
    };
}

void sha256_add(Sha256 *h, const void *data, size_t n) {
    const u8 *rest = data;
    size_t waiting = h->total % 64;
    h->total += n;
    if (waiting) {
        size_t part = MIN(n, 64 - waiting);
        memcpy(h->block + waiting, rest, part);
        rest += part;
        n -= part;
        if (waiting + part < 64) return;
        add_blocks(h, h->block, 1);
    }
    size_t whole = n / 64;
    add_blocks(h, rest, whole);
    memcpy(h->block, rest + whole * 64, n % 64);
}

void sha256_hex(Sha256 *h, char out[65]) {
    // The end is a one, zeros up to the last 8 bytes of a block, and in those the length in bits.
    u64 bits = h->total * 8;
    u8 tail[72] = {0x80};
    size_t waiting = h->total % 64;
    size_t length_at = (waiting < 56 ? 56 : 120) - waiting;
    for (size_t i = 0; i < 8; i++)
        tail[length_at + i] = (u8)(bits >> (56 - 8 * i));
    sha256_add(h, tail, length_at + 8);
    for (int i = 0; i < 8; i++)
        snprintf(out + i * 8, 9, "%08x", h->state[i]);
}
