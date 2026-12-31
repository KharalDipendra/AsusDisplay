// Many values of a monitor at once: what undo goes back to, what Compare switches between, what a
// profile holds.
#pragma once
#include "monitor.h"

typedef struct {
    CodeSet has;
    u16 value[256];
} Snapshot;

static inline void snapshot_put(Snapshot *s, u8 code, u16 value) {
    codes_add(&s->has, code);
    s->value[code] = value;
}
// Only what is this setting's own of `raw`, the value of its code. The rest of the code stays as it
// was in `s`. Pixel cleaning is never put in: writing it back would start it.
void snapshot_put_setting(Snapshot *s, const Setting *setting, u16 raw);

// The two leave out different things.
typedef enum { FOR_UNDO, FOR_PROFILE } SnapshotPurpose;
bool snapshot_covers(Monitor *m, const Setting *s, SnapshotPurpose purpose);

// Takes every covered value that the monitor does not hold back. False if it answered nothing.
bool snapshot_take(Monitor *m, SnapshotPurpose purpose, Snapshot *out, Err *err);

// The picture mode and what makes up the picture on every monitor: brightness, contrast, colour
// temperature and gains.
bool snapshot_is_basic(ProductLine line, u8 code);

// Writes the values in an order in which none undoes another, except those that must not be
// written. `skip_same` leaves out what the monitor has already, going by what it says in this
// round: its own buttons may have changed what it said before. So whoever does not come from a
// snapshot begins a new round first. Returns how many codes were written, or -1.
int snapshot_write(Monitor *m, const Snapshot *s, bool skip_same, Err *err);
