// Memory for everything whose size is not known up front.
//
// An arena hands out pieces of large blocks and gives them all back at once. It belongs to whatever
// ends at the same moment as the things in it: a command, a frame, a message. A function that needs
// memory for its result takes the arena as its first argument, so the call shows how long the
// result lasts. Only one thread may use an arena at a time.
//
//   Arena a = {0};
//   char *path = path_join(&a, folder, "file");
//   arena_release(&a);
#pragma once
#include "types.h"

typedef struct ArenaBlock ArenaBlock;

// Ready to use when all zero.
typedef struct {
    ArenaBlock *head;
} Arena;

// Zeroed and aligned for any type. Never NULL: running out of memory ends the program.
void *arena_alloc(Arena *a, size_t size);
#define NEW(arena, Type) ((Type *)arena_alloc((arena), sizeof(Type)))
#define NEW_ARRAY(arena, Type, count) ((Type *)arena_alloc((arena), sizeof(Type) * (size_t)(count)))

// Gives back everything.
void arena_release(Arena *a);
// The same, but keeps one block, for an arena that is about to be filled again.
void arena_reset(Arena *a);
// Gives back everything in `to` and moves there what is in `from`, for things that change hands.
void arena_move(Arena *to, Arena *from);

// Gives back only what was handed out since the mark was taken.
typedef struct {
    ArenaBlock *block;
    size_t used;
} ArenaMark;
ArenaMark arena_mark(const Arena *a);
void arena_rewind(Arena *a, ArenaMark mark);
