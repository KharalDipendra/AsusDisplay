// The text on the clipboard.
#pragma once
#include "base/arena.h"

// NULL when it holds no text.
char *clipboard_get(Arena *a);
void clipboard_set(const char *text);
