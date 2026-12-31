// What a key means on Linux: the keyboard layout as the X Keyboard extension describes it, symbols as text, and accents.
#pragma once
#include "window.h"

enum { STATE_SHIFT = 1, STATE_LOCK = 2, STATE_CTRL = 4, STATE_ALT = 8, STATE_SUPER = 64 };  // the server's modifier bits
enum { SYM_NUM_LOCK = 0xFF7F };                                       // the symbol of that key

typedef struct { u8 mods, level; } KeyLevel;
typedef struct { u8 mods; u8 count; const KeyLevel *at; } KeyType;    // which modifiers pick which level; no match means level 0
typedef struct { u8 type[4]; u8 groups, width; u32 first; } KeyInfo;  // symbols start at `first`, `width` for each group
typedef struct {
    Arena arena;
    const KeyType *types;
    size_t type_count;
    KeyInfo keys[256];
    const u32 *symbols;
    size_t symbol_count;
    u8 num_lock;                                                      // its modifier bit, 0 when there is none
} Keymap;

bool keymap_read(Keymap *map, const u8 *reply, size_t len);           // the reply to the extension's GetMap request
u32 keymap_symbol(const Keymap *map, u8 keycode, u8 state, int group);
int keymap_key(const Keymap *map, u8 keycode, u8 state, int group);   // KeyCode, the same whatever Shift or the script
u8 keymap_find(const Keymap *map, int key);                           // the keycode that types it, 0 when no key does
u8 state_mods(u8 state);                                              // MOD_ bits

u32 symbol_char(u32 symbol);                                          // Unicode, 0 when it types nothing
bool symbol_is_modifier(u32 symbol);                                  // Shift, AltGr, Caps Lock and the like

// Dead keys and the Compose key. Feed every symbol typed; `out` receives what to insert, which is empty in the middle of a sequence.
typedef struct { u32 first, second; } Compose;
void compose_feed(Compose *c, u32 symbol, char out[32]);
