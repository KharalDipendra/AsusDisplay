// Numbers inside a message or a file, wherever they start. X11 and Wayland speak the machine's own
// byte order, D-Bus and the cursor files little-endian; all we run on is little-endian.
#pragma once
#include "base/types.h"
#include <string.h>

static inline u16 get16(const u8 *p) {
    u16 v;
    memcpy(&v, p, sizeof v);
    return v;
}

static inline u32 get32(const u8 *p) {
    u32 v;
    memcpy(&v, p, sizeof v);
    return v;
}

// Messages are filled up to whole 32-bit words.
static inline size_t padded(size_t len) {
    return (len + 3) & ~(size_t)3;
}
