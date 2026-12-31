// File descriptors, which only Linux has.
#pragma once
#include "types.h"

// Writes all of it, or returns false with the reason in errno.
bool write_fd(int fd, const void *bytes, size_t len);
