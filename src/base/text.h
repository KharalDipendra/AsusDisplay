// Strings: NUL-terminated UTF-8, everywhere in the program.
//
// Upper and lower case mean ASCII letters only. What is compared without regard to case are names
// of settings, files and devices, never prose.
#pragma once
#include "arena.h"

// ---- making strings

// NULL stays NULL.
char *str_dup(Arena *a, const char *s);
char *str_dupn(Arena *a, const char *s, size_t n);
char *str_fmt(Arena *a, const char *fmt, ...) PRINTF(2, 3);
// Without the white space at both ends.
char *str_trim(Arena *a, const char *s);
char *str_lower(Arena *a, const char *s);
char *str_replace(Arena *a, const char *s, const char *from, const char *to);
// Into memory of a fixed size. Cuts what does not fit, but never in the middle of a character.
void copy_text(char *dst, size_t cap, const char *src);

// ---- comparing. A name ending in i ignores case

// Here NULL is allowed, and equal only to NULL.
bool str_eq(const char *a, const char *b);
bool str_eqi(const char *a, const char *b);
// Like strcmp(): below, at or above 0.
int str_cmpi(const char *a, const char *b);
bool str_starts(const char *s, const char *prefix);
bool str_startsi(const char *s, const char *prefix);
bool str_ends(const char *s, const char *suffix);
bool str_endsi(const char *s, const char *suffix);
// Where `needle` is in `haystack`, or NULL. An empty one is nowhere.
const char *str_findi(const char *haystack, const char *needle);
// The same word, apart from case and the white space around `s`.
bool str_is(const char *s, const char *word);
// NULL, empty or only white space.
bool is_blank(const char *s);
static inline bool str_empty(const char *s) {
    return !s || !*s;
}

// ---- single characters

static inline bool is_space(int c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}
static inline bool is_digit(int c) {
    return c >= '0' && c <= '9';
}
static inline int to_lower(int c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
static inline int to_upper(int c) {
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}
// What a hexadecimal digit is worth, or -1 for any other character.
static inline int hex_digit(int c) {
    if (is_digit(c)) return c - '0';
    c = to_lower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
