// Going back to the values from before the first change that was not kept, or giving them up. This
// is what the app calls the baseline; undo.h holds it.
#pragma once
#include "desk.h"

// What the monitor has now becomes the baseline, and the app is told. False when it does not
// answer.
bool baseline_take(Desk *d, MonitorHandle handle, Err *err);
// All of it, because the user said so. While the saved values are shown, the edited ones are meant.
void baseline_keep(Desk *d, MonitorHandle handle);

void baseline_restore(Desk *d, MonitorHandle handle);
// Every monitor, before the program ends.
void baseline_restore_all(Desk *d);
// Shows the saved values, and then the edited ones again. False, with a message for the user, when
// the monitor did not take them all; it is over then. Does nothing when it is so already.
bool baseline_compare(Desk *d, MonitorHandle handle, bool on);
