// The capabilities string a monitor advertises: which VCP codes it has and which values each
// accepts.
#pragma once
#include "base/arena.h"
#include "bus/protocol.h"

typedef struct {
    const char *raw;
    u64 present[4]; // a set of codes
    struct {
        u16 start, len;
    } range[256]; // slice of `pool` for each code
    const u16 *pool;
} Caps;

Caps caps_parse(Arena *a, const char *raw); // `raw` is kept, not copied
static inline bool caps_has(const Caps *c, u8 code) {
    return codes_have(c->present, code);
}
const u16 *caps_values(const Caps *c, u8 code, size_t *len); // NULL and 0 when the code is missing
bool caps_value(const Caps *c, u8 code, u16 value);          // the code lists this value
size_t caps_count(const Caps *c);
// ProArt monitors advertise brightness as "minimum nits, nits at which steps grow to 10".
bool caps_nits(const Caps *c, u16 *min_nits, u16 *div_nits);
void step_to_nits(u16 step, u16 max_step, u16 min_nits, u16 div_nits, char out[24]);

const char *caps_fallback(
    const char *model); // known string for monitors that do not answer; NULL if none

// caps_cache.json: reading the string takes seconds, so it is kept per model, serial number and
// firmware.
char *caps_cache_key(Arena *a, const char *model,
                     const char *serial); // NULL when the model is unknown
char *caps_cache_load(Arena *a, const char *key,
                      const u16 *firmware); // NULL when missing or written by other firmware
void caps_cache_save(const char *key, const char *raw, const u16 *firmware);
void caps_cache_clear(void);
