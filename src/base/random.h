// Random bytes that nobody can guess.
#pragma once
#include "types.h"

// False if the system has none to give.
bool random_bytes(void *out, size_t n);
