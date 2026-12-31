// Modifiers in the text of a keyboard layout: Shift and Mod2 are real ones, which a key press
// reports, and NumLock or LevelThree are virtual ones, which stand for a real one that the layout
// chooses.
#pragma once
#include "keymap_words.h"
#include "base/types.h"

// The 8 real ones, then a bit for each virtual one in the order that their names turned up.
typedef u32 Modifiers;

typedef struct {
    char name[24];
    // The real ones that it stands for, 0 while nothing says so.
    u8 real;
} VirtualModifier;
typedef struct {
    VirtualModifier at[24];
    size_t count;
} VirtualModifiers;

// 0 for "none". A name that is new becomes one more virtual modifier.
Modifiers modifier_named(VirtualModifiers *v, const Token *name);
// Shift+LevelThree
Modifiers read_modifiers(Words *w, VirtualModifiers *v);
// What follows the word virtual_modifiers: NumLock, Alt=0x8;
void read_virtual_modifiers(Words *w, VirtualModifiers *v);
// False when one of the virtual ones stands for nothing.
bool to_real_modifiers(const VirtualModifiers *v, Modifiers mods, u8 *real);
