#include "array.h"
#include <string.h>

void *array_with_gap(Arena *a, const void *at, size_t count, size_t place, size_t item_size) {
    const char *from = at;
    char *to = arena_alloc(a, (count + 1) * item_size);
    size_t before = place * item_size;
    // An empty list may be NULL, which memcpy() does not take.
    if (before) memcpy(to, from, before);
    if (count > place) memcpy(to + before + item_size, from + before, (count - place) * item_size);
    return to;
}

void array_remove(void *at, size_t count, size_t place, size_t item_size) {
    char *gap = (char *)at + place * item_size;
    memmove(gap, gap + item_size, (count - place - 1) * item_size);
}
