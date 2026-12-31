// The fonts in use: the main one in three weights, and others for characters that it lacks.
#pragma once
#include "base/error.h"
#include "base/str_list.h"
#include "font/font.h"
#include "text.h"

#define MAX_FACES 32

typedef struct {
    Font font;
    const char *path;
    int number;      // within a collection file
    float *advances; // of variable fonts, where working one out takes a while; -1: not known yet
} Face;

typedef struct {
    Arena arena;
    StrList paths;         // every font file on the system
    Face faces[MAX_FACES]; // first the main font, one for each Weight
    int count;
    HanStyle han;
    u32 missing[64]; // characters that no font has, so that the search is not repeated
    size_t missing_count;
} FontSet;

bool font_set_open(FontSet *set, Err *err);
void font_set_close(FontSet *set);

// The number of the face to take a character from. The main one also stands in for characters that
// nobody has, and shows its empty box.
int font_set_choose(FontSet *set, u32 codepoint, Weight weight);
bool is_east_asian(u32 codepoint);

float face_advance(Face *face, u32 glyph); // font units
