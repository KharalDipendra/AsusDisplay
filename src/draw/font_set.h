// The fonts in use: the main one in three weights, and others for characters that it lacks.
#pragma once
#include "base/error.h"
#include "base/str_list.h"
#include "face.h"
#include "text.h"

#define MAX_FACES 32

// Where a character that the main font lacks was found, so that the search is not repeated.
typedef struct {
    u32 codepoint;
    // The one that was wanted.
    HanStyle han;
    // -1: no font has it.
    int face;
} KnownFallback;

// For characters that none of the usual fonts has: looks into every font on the system, a few at
// the end of each frame.
typedef struct {
    // A bit for each character that this ever looked for.
    u32 asked[0x40000 / 32];
    // What it is looking for, and the number of the file that comes next.
    u32 wanted[64];
    size_t count, next;
    // Some of them.
    bool found;
    // Others came up when it was too late to look for them as well.
    bool again;
} WideSearch;

typedef struct {
    Arena arena;
    // Every font file on the system.
    StrList paths;
    // First the main font, one for each Weight.
    Face faces[MAX_FACES];
    int count;
    HanStyle han;
    // By the last bits of the character.
    KnownFallback fallbacks[1024];
    WideSearch search;
    // How many times characters have moved to another face.
    u32 generation;
} FontSet;

// `set` has to be all zero.
bool font_set_open(FontSet *set, Err *err);
void font_set_close(FontSet *set);

// The number of the face to take a character from. The main one also stands in for characters that
// nobody has, and shows its empty box.
int font_set_choose(FontSet *set, u32 codepoint, Weight weight);
// Goes on looking for the characters that font_set_choose() did not find, for a few milliseconds.
// Returns true when another frame is needed: there is more to look for, or something was found.
bool font_set_search(FontSet *set);
bool is_east_asian(u32 codepoint);
