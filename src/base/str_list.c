#include "str_list.h"
#include "buf.h"
#include "text.h"
#include <stdlib.h>
#include <string.h>

void list_push(StrList *l, const char *s) {
    if (l->len == l->cap) {
        size_t cap = l->cap ? l->cap * 2 : 8;
        const char **bigger = NEW_ARRAY(l->arena, const char *, cap);
        if (l->len) memcpy(bigger, l->at, l->len * sizeof *bigger);
        l->at = bigger;
        l->cap = cap;
    }
    l->at[l->len++] = s;
}

bool list_has(const StrList *l, const char *s) {
    for (size_t i = 0; i < l->len; i++)
        if (str_eq(l->at[i], s)) return true;
    return false;
}

static int by_bytes(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

void list_sort(StrList *l) {
    if (l->len) qsort(l->at, l->len, sizeof *l->at, by_bytes);
}

char *list_join(Arena *a, const StrList *l, const char *separator) {
    Buf b = {.arena = a};
    for (size_t i = 0; i < l->len; i++) {
        if (i) buf_puts(&b, separator);
        buf_puts(&b, l->at[i]);
    }
    return buf_str(&b);
}

StrList str_split(Arena *a, const char *s, char separator) {
    StrList pieces = {.arena = a};
    for (const char *hit; (hit = strchr(s, separator)); s = hit + 1)
        list_push(&pieces, str_dupn(a, s, (size_t)(hit - s)));
    list_push(&pieces, str_dup(a, s));
    return pieces;
}
