// Lists that live in an arena: one more in them, and one less.
#pragma once
#include "arena.h"

// A copy of the list with a gap at `place`, for the caller to fill. The old list stays in the
// arena.
void *array_with_gap(Arena *a, const void *at, size_t count, size_t place, size_t item_size);
// Those behind `place` move up.
void array_remove(void *at, size_t count, size_t place, size_t item_size);
