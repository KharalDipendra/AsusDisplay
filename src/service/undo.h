// What one monitor had before the changes that were not kept: taking it, and asking for it.
// Knows no desk, so that the desk can tell the app each value together with the one to go back to.
// Going back is in baseline.h.
#pragma once
#include "monitor/snapshot.h"

typedef struct {
    // `values` were taken.
    bool is_taken;
    Snapshot values;
    // Not every setting that `values` has a value for: some could not be used when it was taken.
    bool takes_part[SETTING_COUNT];
    // The monitor shows `values`, and `edited` waits to be written back. For baseline.c.
    bool is_comparing;
    Snapshot edited;
} Undo;

// The value to go back to. False when the setting takes no part, or nothing was taken yet.
bool undo_value(const Undo *u, const Setting *s, u16 *out);
// What the monitor has now is what to go back to, which ends a comparison. Leaves all as it was and
// returns false when it does not answer.
bool undo_take(Undo *u, Monitor *m, Err *err);
// Only this setting, if it can be restored at all.
void undo_take_setting(Undo *u, Monitor *m, const Setting *s);
