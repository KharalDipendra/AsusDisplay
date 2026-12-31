#include "sha256.h"
#include <stdio.h>
#if defined __x86_64__
#include <cpuid.h>
#include <immintrin.h>
#define HAVE_SHA_NI 1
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

static void blocks_plain(u32 s[8], const u8 *p, size_t count) {
    for (; count--; p += 64) {
        u32 w[64], v[8];
        for (int i = 0; i < 16; i++)
            w[i] = (u32)p[i * 4] << 24 | (u32)p[i * 4 + 1] << 16 | (u32)p[i * 4 + 2] << 8
                   | p[i * 4 + 3];
        for (int i = 16; i < 64; i++)
            w[i] = w[i - 16] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7]
                   + (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
        memcpy(v, s, sizeof v);
        for (int i = 0; i < 64; i++) {
            u32 t1 = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25))
                     + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            u32 t2 = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22))
                     + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            memmove(v + 1, v, 7 * sizeof *v);
            v[4] += t1;
            v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; i++)
            s[i] += v[i];
    }
}

#if HAVE_SHA_NI
__attribute__((target("sha,sse4.1,ssse3"))) static void blocks_sha_ni(u32 s[8], const u8 *p,
                                                                      size_t count) {
    const __m128i swap = _mm_set_epi64x(0x0c0d0e0f08090a0bLL, 0x0405060700010203LL);
    __m128i t = _mm_shuffle_epi32(_mm_loadu_si128((const __m128i *)s), 0xB1);
    __m128i s1 = _mm_shuffle_epi32(_mm_loadu_si128((const __m128i *)(s + 4)), 0x1B);
    __m128i s0 = _mm_alignr_epi8(t, s1, 8);
    s1 = _mm_blend_epi16(s1, t, 0xF0);
    for (; count--; p += 64) {
        __m128i a = s0, b = s1, w[4];
        for (int i = 0; i < 4; i++)
            w[i] = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i *)(p + i * 16)), swap);
        for (int r = 0; r < 16; r++) {
            __m128i m = w[r & 3];
            if (r >= 4) { // message schedule for the next four words
                m = _mm_sha256msg1_epu32(m, w[(r + 1) & 3]);
                m = _mm_add_epi32(m, _mm_alignr_epi8(w[(r + 3) & 3], w[(r + 2) & 3], 4));
                m = w[r & 3] = _mm_sha256msg2_epu32(m, w[(r + 3) & 3]);
            }
            __m128i k = _mm_add_epi32(m, _mm_load_si128((const __m128i *)(K + r * 4)));
            s1 = _mm_sha256rnds2_epu32(s1, s0, k);
            s0 = _mm_sha256rnds2_epu32(s0, s1, _mm_shuffle_epi32(k, 0x0E));
        }
        s0 = _mm_add_epi32(s0, a);
        s1 = _mm_add_epi32(s1, b);
    }
    t = _mm_shuffle_epi32(s0, 0x1B);
    s1 = _mm_shuffle_epi32(s1, 0xB1);
    _mm_storeu_si128((__m128i *)s, _mm_blend_epi16(t, s1, 0xF0));
    _mm_storeu_si128((__m128i *)(s + 4), _mm_alignr_epi8(s1, t, 8));
}
static bool has_sha_ni(void) {
    u32 a, b, c, d;
    return __get_cpuid_count(7, 0, &a, &b, &c, &d) && b & bit_SHA
           && __builtin_cpu_supports("sse4.1");
}
#endif

static void blocks(u32 s[8], const u8 *p, size_t count) {
#if HAVE_SHA_NI
    static int ni = -1;
    if (ni < 0) ni = has_sha_ni();
    if (ni) {
        blocks_sha_ni(s, p, count);
        return;
    }
#endif
    blocks_plain(s, p, count);
}

void sha256_init(Sha256 *h) {
    *h = (Sha256){.state = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c,
                            0x1f83d9ab, 0x5be0cd19}};
}
void sha256_add(Sha256 *h, const void *data, size_t n) {
    const u8 *p = data;
    size_t used = h->total % 64;
    h->total += n;
    if (used) {
        size_t part = MIN(n, 64 - used);
        memcpy(h->block + used, p, part);
        p += part;
        n -= part;
        if (used + part < 64) return;
        blocks(h->state, h->block, 1);
    }
    blocks(h->state, p, n / 64);
    memcpy(h->block, p + n / 64 * 64, n % 64);
}
void sha256_hex(Sha256 *h, char out[65]) {
    u64 bits = h->total * 8;
    u8 tail[72] = {0x80};
    size_t pad = (h->total % 64 < 56 ? 56 : 120) - h->total % 64;
    for (int i = 0; i < 8; i++)
        tail[pad + (size_t)i] = (u8)(bits >> (56 - 8 * i));
    sha256_add(h, tail, pad + 8);
    for (int i = 0; i < 8; i++)
        snprintf(out + i * 8, 9, "%08x", h->state[i]);
}
