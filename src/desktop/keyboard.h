// What a key press means on Linux: the keyboard layout as the X Keyboard extension models it, X11's
// symbols as text, and accents. The X11 and the Wayland side both fill in a Keymap and share the
// rest.
#pragma once
#include "base/arena.h"
#include "base/keys.h"

// ---- the layout

// The modifiers that are in force, as X11 and Wayland report them.
enum {
    STATE_SHIFT = 1 << 0,
    STATE_LOCK = 1 << 1,
    STATE_CTRL = 1 << 2,
    STATE_ALT = 1 << 3,
    STATE_SUPER = 1 << 6,
};

// These modifiers together pick this level.
typedef struct {
    u8 mods, level;
} KeyLevel;
// How the modifiers pick a key's level. Only those in `mods` matter; a combination that isn't
// listed means level 0.
typedef struct {
    u8 mods;
    u8 count;
    const KeyLevel *at;
} KeyType;
// What one key has: up to four groups, which are the layouts the person switches between, with
// `width` levels each. Its symbols start at `first`, group after group.
typedef struct {
    u8 type[4];
    u8 groups, width;
    u32 first;
} KeyInfo;
// Keys go by their X11 keycode, which is the kernel's plus 8.
typedef struct {
    Arena arena;
    const KeyType *types;
    size_t type_count;
    KeyInfo keys[256];
    const u32 *symbols;
    // The modifier bit of Num Lock, 0 when there is none.
    u8 num_lock;
} Keymap;

u32 keymap_symbol(const Keymap *map, u8 keycode, u8 state, int group);
// The KeyCode for shortcuts: the same whatever Shift or the script in use.
int keymap_key(const Keymap *map, u8 keycode, u8 state, int group);
// The keycode of the key that keymap_key() gives `key` for, 0 when no key does.
u8 keymap_find(const Keymap *map, int key);
// The MOD_ bits.
u8 state_mods(u8 state);

// ---- symbols

enum { SYMBOL_NUM_LOCK = 0xFF7F };

// Unicode, 0 when it types nothing.
u32 symbol_char(u32 symbol);
// Shift, AltGr, Caps Lock and the like.
bool symbol_is_modifier(u32 symbol);
bool symbol_is_keypad(u32 symbol);

// ---- accents

// Where we are in a sequence of the Compose key or a dead key, which are the keys that wait for the
// next letter.
typedef struct {
    u32 first, second;
} Compose;
// Feed every symbol typed. `out` receives the text to insert, which is empty in the middle of a
// sequence.
void compose_feed(Compose *c, u32 symbol, char out[32]);
