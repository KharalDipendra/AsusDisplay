// Shared by the three files behind monitor.h: monitor.c (finding and raw access), monitor_settings.c (one setting), monitor_batch.c.
#pragma once
#include "monitor.h"

bool monitor_known(const Monitor *m, u8 code);                     // has this code been read or written since the last mode change?
bool monitor_known_as(const Monitor *m, u8 code, u16 value);
void monitor_pause(const Monitor *m, u32 ms);                      // time the hardware needs; skipped in tests
const Caps *monitor_caps_if_any(Monitor *m);
// Writes a picture mode. Two ProArt presets only take after their group was chosen first.
bool monitor_set_mode(Monitor *m, u8 code, u16 value, Err *err);
static inline bool is_proart_mode(const Feature *f) { return f->code == VCP_PROART_PRESET && str_eq(f->key, "mode"); }
static inline bool is_changeable(const Feature *f) { return f->kind != KIND_ACTION && f->kind != KIND_INFO && !f->force; }
