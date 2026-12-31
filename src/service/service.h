// The thread that owns the monitors and everything else that is plugged in, while the app runs.
// What it can be asked and what it tells is in channel.h.
#pragma once
#include "saved/preferences.h"

// `list_missing` also reports the settings a monitor does not have, with the reason (--all-vcp).
// `wake` is called when there are new events (see channel_open()).
void service_start(const Preferences *preferences, bool list_missing, void (*wake)(void));
// Lets it finish what waits, put back what was only for the time being and end. False when it is
// still busy after the timeout: the program then has to end without it.
bool service_stop(u32 timeout_ms);
