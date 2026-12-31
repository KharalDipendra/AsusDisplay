// Windows only: the UTF-16 that Win32 calls take and return. Strings are UTF-8 everywhere else, so
// they are converted right at the call.
#pragma once
#include "arena.h"
#include <wchar.h>

wchar_t *utf16(Arena *a, const char *s);
char *utf8_from16(Arena *a, const wchar_t *w);
char *utf8_from16n(Arena *a, const wchar_t *w, size_t n);

// A path for a Win32 call, in the form that also works when it is very long.
wchar_t *wide_path(Arena *a, const char *path);
