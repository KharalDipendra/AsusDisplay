// The monitor's DDC/CI wire: /dev/i2c-N on Linux, the dxva2 physical monitor calls on Windows.
// There is one implementation per system, picked by the Makefile. No table of callbacks sits in
// between.
#pragma once
#include "protocol.h"
#include "base/arena.h"
#include "base/error.h"

typedef struct {
    int bus;                 // Linux: only this I2C bus; -1 looks at every connector
    double sleep_multiplier; // stretches the pauses the DDC standard asks for
    bool no_cache, verbose;
} DdcOptions;
#define DDC_DEFAULTS ((DdcOptions){.bus = -1, .sleep_multiplier = 1.0})

typedef struct Ddc Ddc;
typedef struct {
    Ddc *ddc;
    const char *id; // "/dev/i2c-5" or "\\.\DISPLAY1", which gets "#1" for the second monitor of a
                    // cloned desktop
    const char *connector; // "DP-1"; NULL when unknown
    const char *os_name;   // what the system calls it; NULL when unknown
    Edid edid;
    bool has_edid;
} Display;

// Every monitor that may speak DDC/CI. The displays, their strings and the Ddc live in `a`;
// ddc_close() gives back the handles only, so call it before the arena goes. A Ddc is for one
// thread at a time; different ones may be used side by side.
Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count);
char *ddc_hint(Arena *a); // what to try when none was found; NULL if there is nothing useful to say
bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err);
bool ddc_set(Ddc *d, u8 code, u16 value, Err *err);
char *ddc_caps(Ddc *d, Arena *a, Err *err); // the capabilities string; NULL on error
void ddc_close(Ddc *d);
