#include "text.h"
#include "buf.h"
#include "utf8.h"
#include <stdarg.h>
#include <string.h>

// ---- making strings

char *str_dupn(Arena *a, const char *s, size_t n) {
    char *copy = arena_alloc(a, n + 1);
    memcpy(copy, s, n);
    return copy;
}

char *str_dup(Arena *a, const char *s) {
    return s ? str_dupn(a, s, strlen(s)) : NULL;
}

char *str_fmt(Arena *a, const char *fmt, ...) {
    Buf b = {.arena = a};
    va_list args;
    va_start(args, fmt);
    buf_vfmt(&b, fmt, args);
    va_end(args);
    return buf_str(&b);
}

static const char *skip_space(const char *s) {
    while (is_space((u8)*s))
        s++;
    return s;
}

char *str_trim(Arena *a, const char *s) {
    s = skip_space(s);
    size_t n = strlen(s);
    while (n && is_space((u8)s[n - 1]))
        n--;
    return str_dupn(a, s, n);
}

char *str_lower(Arena *a, const char *s) {
    char *lower = str_dup(a, s);
    for (char *c = lower; *c; c++)
        *c = (char)to_lower(*c);
    return lower;
}

char *str_replace(Arena *a, const char *s, const char *from, const char *to) {
    size_t from_len = strlen(from);
    if (!from_len) return str_dup(a, s);
    Buf b = {.arena = a};
    for (const char *hit; (hit = strstr(s, from)); s = hit + from_len) {
        buf_putn(&b, s, (size_t)(hit - s));
        buf_puts(&b, to);
    }
    buf_puts(&b, s);
    return buf_str(&b);
}

void copy_text(char *dst, size_t cap, const char *src) {
    size_t n = strlen(src);
    if (n >= cap) n = utf8_cut(src, cap - 1);
    memmove(dst, src, n);
    dst[n] = 0;
}

// ---- comparing

bool str_eq(const char *a, const char *b) {
    return a == b || (a && b && strcmp(a, b) == 0);
}

int str_cmpi(const char *a, const char *b) {
    for (;; a++, b++) {
        int difference = to_lower((u8)*a) - to_lower((u8)*b);
        if (difference || !*a) return difference;
    }
}

bool str_eqi(const char *a, const char *b) {
    return a == b || (a && b && str_cmpi(a, b) == 0);
}

bool str_starts(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

bool str_startsi(const char *s, const char *prefix) {
    for (; *prefix; s++, prefix++)
        if (to_lower((u8)*s) != to_lower((u8)*prefix)) return false;
    return true;
}

bool str_ends(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

bool str_endsi(const char *s, const char *suffix) {
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && str_cmpi(s + n - m, suffix) == 0;
}

const char *str_findi(const char *haystack, const char *needle) {
    if (!*needle) return NULL;
    for (; *haystack; haystack++)
        if (str_startsi(haystack, needle)) return haystack;
    return NULL;
}

bool is_blank(const char *s) {
    return !s || !*skip_space(s);
}

bool str_is(const char *s, const char *word) {
    s = skip_space(s);
    return str_startsi(s, word) && is_blank(s + strlen(word));
}
