// The characters inside a UTF-8 string, one by one, and text from outside that may not be UTF-8.
#pragma once
#include "arena.h"

// Stands in for every byte that is not part of a character.
enum { UTF8_REPLACEMENT = 0xFFFD };

// Reads one character and moves on behind it. 0 at the end of the string.
u32 utf8_next(const char **s);
// Writes one character and returns its length in bytes.
int utf8_put(char out[4], u32 character);
// How many characters there are.
size_t utf8_len(const char *s);
// The length in bytes of the longest beginning of `s` that has at most `max` bytes and does not end
// inside a character. `s` has to be longer than `max`.
size_t utf8_cut(const char *s, size_t max);

// Whether these bytes can be used as a string: UTF-8, and no NUL among them. A NUL that `len` does
// not count has to follow the last one, as read_bytes() leaves it.
bool utf8_valid(const Bytes *text);
// A string from any bytes, up to the first NUL.
char *utf8_clean(Arena *a, const u8 *bytes, size_t n);
