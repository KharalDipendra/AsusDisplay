// Which monitors are there, and which of them somebody means.
#pragma once
#include "monitor.h"

// Every monitor that answers DDC/CI, those of ASUS first, then by id. They live in `a`, but
// monitors_close() has to be called before it goes.
Monitor *monitors_find(Arena *a, const DdcOptions *options, size_t *count);
void monitors_close(Monitor *monitors, size_t count);

// The indexes of the monitors that `wanted` names: "all", an index, a part of the model's name, or
// a whole id, connector or serial number. NULL stands for the first.
bool monitors_select(Arena *a, const Monitor *monitors, size_t count, const char *wanted,
                     size_t **picked, size_t *picked_count, Err *err);
