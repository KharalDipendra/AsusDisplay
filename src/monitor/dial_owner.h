// The dial of a ProArt monitor works either its on-screen menu or the computer.
#pragma once
#include "monitor.h"

// Hands the dial to the computer. True as well when it already is, or when this monitor offers no
// choice; false if the monitor does not answer.
bool monitor_claim_dial(Monitor *m);
