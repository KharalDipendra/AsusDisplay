// See memory_linux.h.
#include "memory_linux.h"
#include "base/types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *checked(void *memory) {
    if (memory) return memory;
    fputs("asusdisplay: out of memory\n", stderr);
    abort();
}

void *new_memory(size_t size) {
    return checked(calloc(1, size));
}

void *grown_list(void *list, size_t *room, size_t needed, size_t item_size) {
    if (needed <= *room) return list;
    *room = MAX(needed, *room * 2);
    return checked(realloc(list, *room * item_size));
}

u8 *bytes_room(ByteQueue *b, size_t extra) {
    if (b->start == b->end) bytes_clear(b);
    if (b->at && b->room - b->end >= extra) return b->at + b->end;

    size_t used = bytes_len(b);
    if (b->start) memmove(b->at, b->at + b->start, used);
    b->start = 0;
    b->end = used;
    b->at = grown_list(b->at, &b->room, used + MAX(extra, 1), 1);
    return b->at + b->end;
}

void bytes_put(ByteQueue *b, const void *data, size_t len) {
    if (!len) return;
    memcpy(bytes_room(b, len), data, len);
    b->end += len;
}

void bytes_free(ByteQueue *b) {
    free(b->at);
    *b = (ByteQueue){0};
}
