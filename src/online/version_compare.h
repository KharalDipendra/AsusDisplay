// Comparing version numbers by the rules of semantic versioning. A "v" in front is allowed, missing
// parts count as 0, and build metadata after "+" does not count.
#pragma once
#include "base/types.h"

// Below, at or above 0. Text that is no version sorts before all that are.
int version_compare(const char *a, const char *b);
// False as well when one of them is no version.
bool version_is_newer(const char *current, const char *latest);
