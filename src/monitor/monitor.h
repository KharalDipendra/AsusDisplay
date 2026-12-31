// One monitor: reads and writes settings by name, remembers what it last saw, and knows the quirks
// of ASUS hardware.
#pragma once
#include "base/arena.h"
#include "base/error.h"
#include "bus/ddc.h"
#include "capabilities.h"
#include "catalog.h"

enum { PIXEL_CLEANING_BIT = 0x0010 };

typedef struct {
    u16 current, max;
    bool unavailable; // the monitor has the setting but locks it in the current mode
    bool is_toggle, on;
    const char *selected; // name of the active choice; NULL if none
    char text[96];        // what to show
} Reading;

// Values for several codes at once: profiles, undo and compare.
typedef struct {
    CodeSet has;
    u16 value[256];
} VcpSet;
static inline bool set_has(const VcpSet *s, u8 code) {
    return codes_have(&s->has, code);
}
static inline void set_put(VcpSet *s, u8 code, u16 value) {
    codes_add(&s->has, code);
    s->value[code] = value;
}
static inline void set_drop(VcpSet *s, u8 code) {
    codes_drop(&s->has, code);
}
static inline size_t set_count(const VcpSet *s) {
    return codes_count(&s->has);
}

// Replies collected during one refresh, so a code shared by several settings is read once.
typedef struct {
    u8 state[256];
    Vcp vcp[256];
    const char *error[256];
    Arena *arena;
} ReadCache;

typedef struct {
    // Fixed once opened. The strings live in `arena`.
    const char *id, *connector, *model; // connector may be NULL
    Edid edid;
    bool has_edid;
    ProductLine line;
    bool is_asus, is_oled, is_dock, is_self_calibrating, usage_in_minutes;
    // Settings.
    bool use_cache;   // keep the capabilities string on disk
    bool skip_sleeps; // tests
    // Private to monitor.c.
    Arena arena;
    Ddc *ddc;
    Caps caps;
    Err caps_err;
    u8 caps_state, version_state, catalog_state, supported_state, old_layout_state;
    Vcp version, shadow[256];
    CodeSet known; // the codes whose `shadow` is still true
    Feature features[MAX_FEATURES];
    bool supported[MAX_FEATURES];
    size_t feature_count;
} Monitor;

// Every monitor that answers DDC/CI, ASUS first, then by id.
Monitor *monitors_find(Arena *a, const DdcOptions *options, size_t *count);
void monitors_close(Monitor *m, size_t count);
void monitor_init(Monitor *m, const Display *d);
// "all", an index, or part of a model name, or a whole id, connector or serial number. NULL picks
// the first.
bool monitors_select(Arena *a, const Monitor *m, size_t count, const char *selector,
                     size_t **picked, size_t *picked_count, Err *err);

bool monitor_get(Monitor *m, u8 code, Vcp *out, Err *err); // raw access
bool monitor_set(Monitor *m, u8 code, u16 value, Err *err);
bool monitor_get_cached(Monitor *m, u8 code, ReadCache *cache, Vcp *out, Err *err);
const Caps *monitor_caps(Monitor *m, Err *err); // NULL when the monitor gives none
bool monitor_firmware(Monitor *m, u16 *version);
bool monitor_mcu_firmware(Monitor *m, u16 *version);
bool monitor_new_table(Monitor *m);
bool monitor_old_layout(Monitor *m);
bool monitor_is_blocked(Monitor *m, u8 code); // undo, compare and profiles must not write it
bool monitor_speaks_asus(Monitor *m);

const Feature *monitor_feature(Monitor *m, const char *key); // case-insensitive; NULL if unknown
size_t monitor_features(Monitor *m, bool all, const Feature *out[MAX_FEATURES]);
const char *monitor_unsupported(Monitor *m, const Feature *f,
                                Arena *a); // the reason, or NULL when supported

bool monitor_read(Monitor *m, const Feature *f, ReadCache *cache, Reading *out,
                  Err *err); // cache may be NULL
bool monitor_write(Monitor *m, const Feature *f, const char *input, bool force, Err *err);
bool monitor_write_toggles(Monitor *m, const u16 *bits, const bool *on, size_t count, Err *err);
bool choice_is_declared(const Feature *f, u16 value, const u16 *declared, size_t count);
void describe(const Feature *f, Vcp vcp, Reading *out);
bool is_locked(const Feature *f, Vcp vcp);

int monitor_apply(Monitor *m, const VcpSet *values, bool skip_unchanged,
                  Err *err); // codes written, -1 on error
bool monitor_is_undoable(Monitor *m, const Feature *f);
void monitor_undo_snapshot(Monitor *m, ReadCache *cache, VcpSet *out); // cache may be NULL
void monitor_compare_snapshot(Monitor *m, ReadCache *cache, VcpSet *out);
