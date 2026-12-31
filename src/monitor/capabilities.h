// The capabilities string of a monitor: which codes it has, and which values it takes for each.
#pragma once
#include "base/arena.h"
#include "bus/protocol.h"

typedef struct {
    const char *raw;
    CodeSet codes;
    // Each code's values are a piece of `pool`.
    const u16 *pool;
    struct {
        u16 start, len;
    } range[256];
} Caps;

// `raw` is kept, not copied.
Caps caps_parse(Arena *a, const char *raw);
static inline bool caps_has(const Caps *c, u8 code) {
    return codes_have(&c->codes, code);
}
// NULL and 0 when the code is not there.
const u16 *caps_values(const Caps *c, u8 code, size_t *count);
bool caps_value(const Caps *c, u8 code, u16 value);
// ProArt monitors list two values for the brightness: how many nits the lowest step has, and from
// how many nits on the steps are 10 apart.
bool caps_nits(const Caps *c, u16 *lowest, u16 *coarse);

// What is known of monitors that do not send the string. NULL for all others.
const char *caps_fallback(const char *model);

// ---- caps_cache.json

// Reading the string takes seconds, so it is kept by model, serial number and firmware. `serial`
// and `firmware` may be NULL.
// NULL when the model is unknown.
char *caps_cache_key(Arena *a, const char *model, const char *serial);
// NULL when there is none, or one of another firmware.
char *caps_cache_load(Arena *a, const char *key, const u16 *firmware);
void caps_cache_save(const char *key, const char *raw, const u16 *firmware);
void caps_cache_clear(void);
