#include "arena.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ALIGNMENT = 16 };

// The newest block comes first and is the only one with room left.
struct ArenaBlock {
    _Alignas(ALIGNMENT) ArenaBlock *next;
    size_t used, cap;
    _Alignas(ALIGNMENT) u8 data[];
};

// The size of a whole block, unless a single piece needs more.
enum { BLOCK_SIZE = 64 * 1024 };

// Kept out of line, because arena_alloc() is on every hot path and rarely gets here.
static __attribute__((noinline)) ArenaBlock *new_block(ArenaBlock *next, size_t cap) {
    ArenaBlock *block = malloc(sizeof *block + cap);
    if (!block) {
        fputs("asusdisplay: out of memory\n", stderr);
        abort();
    }
    block->next = next;
    block->used = 0;
    block->cap = cap;
    return block;
}

void *arena_alloc(Arena *a, size_t size) {
    size = (size + ALIGNMENT - 1) & ~(size_t)(ALIGNMENT - 1);
    ArenaBlock *block = a->head;
    if (!block || block->cap - block->used < size) {
        block = new_block(a->head, MAX(size, BLOCK_SIZE - sizeof *block));
        a->head = block;
    }
    void *piece = block->data + block->used;
    block->used += size;
    return memset(piece, 0, size);
}

ArenaMark arena_mark(const Arena *a) {
    return (ArenaMark){a->head, a->head ? a->head->used : 0};
}

void arena_rewind(Arena *a, ArenaMark mark) {
    while (a->head && a->head != mark.block) {
        ArenaBlock *next = a->head->next;
        free(a->head);
        a->head = next;
    }
    if (a->head) a->head->used = mark.used;
}

void arena_reset(Arena *a) {
    if (!a->head) return;
    ArenaBlock *oldest = a->head;
    while (oldest->next)
        oldest = oldest->next;
    arena_rewind(a, (ArenaMark){oldest, 0});
}

void arena_release(Arena *a) {
    arena_rewind(a, (ArenaMark){0});
}

void arena_move(Arena *to, Arena *from) {
    arena_release(to);
    *to = *from;
    *from = (Arena){0};
}
