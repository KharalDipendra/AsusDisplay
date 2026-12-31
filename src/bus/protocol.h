// What a monitor's controls speak in: two-byte values, addressed by a one-byte "VCP code".
#pragma once
#include "base/types.h"

// The answer to a request for one code.
typedef struct {
    u16 current, max;
} Vcp;

// One bit for each of the 256 codes. A set starts out as zeroes.
typedef struct {
    u64 bits[4];
} CodeSet;

static inline bool codes_have(const CodeSet *set, u8 code) {
    return set->bits[code / 64] >> (code % 64) & 1;
}
static inline void codes_add(CodeSet *set, u8 code) {
    set->bits[code / 64] |= 1ull << (code % 64);
}
static inline void codes_drop(CodeSet *set, u8 code) {
    set->bits[code / 64] &= ~(1ull << (code % 64));
}
static inline size_t codes_count(const CodeSet *set) {
    size_t count = 0;
    for (size_t i = 0; i < COUNT(set->bits); i++)
        count += (size_t)__builtin_popcountll(set->bits[i]);
    return count;
}
