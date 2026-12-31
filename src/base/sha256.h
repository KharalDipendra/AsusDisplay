// SHA-256, which downloaded updates are checked with.
#pragma once
#include "types.h"

typedef struct {
    u32 state[8];
    // How many bytes went in. Those that do not fill a block wait in `block`.
    u64 total;
    u8 block[64];
    // The processor has instructions for this.
    bool use_instructions;
} Sha256;

void sha256_init(Sha256 *h);
void sha256_add(Sha256 *h, const void *data, size_t n);
// Ends the hash and writes it in lower-case hex. After that `h` has to be started again.
void sha256_hex(Sha256 *h, char out[65]);
