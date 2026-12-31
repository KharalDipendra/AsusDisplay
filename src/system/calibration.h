// Starts ASUS's own calibration program: ProArt CaliContrO, or else ProArt Calibration. Both exist
// for Windows only.
#pragma once
#include "base/arena.h"
#include "base/error.h"

// `serial` and `preset` may be NULL. Returns what was started, as a sentence, or NULL on error.
char *proart_calibration_launch(Arena *a, const char *model, const char *serial, const char *preset,
                                Err *err);
