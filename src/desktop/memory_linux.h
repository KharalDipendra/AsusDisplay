// Memory that grows as needed and is kept for the next time: for messages and lists of which nobody
// knows how long they get. The program ends when there is none left.
#pragma once
#include "base/types.h"

// Bytes are added at `end` and taken away at `start`.
typedef struct {
    u8 *at;
    size_t start, end, room;
} ByteQueue;

// Makes room for `extra` bytes and returns where they go. Whoever writes them moves `end`.
u8 *bytes_room(ByteQueue *b, size_t extra);
void bytes_put(ByteQueue *b, const void *data, size_t len);
void bytes_free(ByteQueue *b);

static inline void bytes_clear(ByteQueue *b) {
    b->start = b->end = 0;
}
static inline size_t bytes_len(const ByteQueue *b) {
    return b->end - b->start;
}

// A list with room for `needed` items of `item_size` bytes. `room` counts items.
void *grown_list(void *list, size_t *room, size_t needed, size_t item_size);
// All zero.
void *new_memory(size_t size);
