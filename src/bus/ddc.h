// The monitor's DDC/CI wire: reads and writes VCP codes on the monitors that are plugged in.
// ddc_linux.c talks to /dev/i2c-N, ddc_windows.c uses the physical monitor calls of dxva2; the
// Makefile picks one. Both keep the pauses between messages that monitors need.
#pragma once
#include "edid.h"
#include "protocol.h"
#include "base/arena.h"
#include "base/error.h"

// ---- finding monitors

typedef struct {
    // Linux: look at this I2C bus alone. -1 looks at every connector.
    int bus;
    // Stretches or shortens every pause, for monitors that are slower or faster than the standard.
    double sleep_multiplier;
    bool no_cache, verbose;
} DdcOptions;
#define DDC_DEFAULTS ((DdcOptions){.bus = -1, .sleep_multiplier = 1.0})

typedef struct Ddc Ddc;
typedef struct {
    Ddc *ddc;
    // "/dev/i2c-5" or "\\.\DISPLAY1", which gets "#1" for the second monitor of a cloned desktop.
    const char *id;
    const char *connector; // "DP-1"; NULL when unknown
    const char *os_name;   // what the system calls it; NULL when unknown
    Edid edid;
    bool has_edid;
} Display;

// Every monitor that may speak DDC/CI. The displays, their texts and the Ddc live in `a`;
// ddc_close() gives back the handles only, so call it before the arena goes. A Ddc is for one
// thread at a time; different ones may be used side by side.
Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count);
void ddc_close(Ddc *d);
// As in DdcOptions, from the next message on.
void ddc_set_sleep_multiplier(Ddc *d, double multiplier);
// What to try when no monitor was found. NULL if there is nothing useful to say.
char *ddc_hint(Arena *a);

// ---- talking to one

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err);
// The last ddc_get() got no answer at all, not even a damaged one or that the monitor doesn't have
// this code.
bool ddc_is_silent(const Ddc *d);
bool ddc_set(Ddc *d, u8 code, u16 value, Err *err);
// The capabilities string, or NULL on error.
char *ddc_caps(Ddc *d, Arena *a, Err *err);

// ---- shared by both implementations (ddc.c)

// 0.1 to 20, and 1.0 for anything that is not a positive number.
double sane_sleep_multiplier(double multiplier);
// Turns the bytes of a capabilities string into text: without the padding at the end, and with
// stray NUL bytes in the middle made visible so that nothing behind them is lost. Changes `raw`.
char *caps_text(Arena *a, u8 *raw, size_t len, bool trim_spaces);
