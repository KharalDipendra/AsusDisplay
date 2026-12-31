// SHA-256, used to check downloaded updates. Uses the CPU's SHA instructions when it has them.
#pragma once
#include "base.h"

typedef struct {
    u32 state[8];
    u64 total;
    u8 block[64];
} Sha256;
void sha256_init(Sha256 *h);
void sha256_add(Sha256 *h, const void *data, size_t n);
void sha256_hex(Sha256 *h, char out[65]); // finishes the hash; lower-case hex
