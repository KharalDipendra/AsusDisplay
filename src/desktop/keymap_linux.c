// Looks keys up in a keyboard layout: which symbol a key types, and which key a shortcut means.
#include "keyboard.h"
#include "base/text.h"

// ---- symbols

static int level_of(const KeyType *type, u8 state) {
    u8 held = state & type->mods;
    for (int i = 0; i < type->count; i++)
        if (type->at[i].mods == held) return type->at[i].level;
    return 0;
}

u32 keymap_symbol(const Keymap *map, u8 keycode, u8 state, int group) {
    const KeyInfo *key = &map->keys[keycode];
    if (!key->groups || !key->width) return 0;
    group %= key->groups;
    size_t type = key->type[group];
    int level = type < map->type_count ? level_of(&map->types[type], state) : 0;
    if (level >= key->width) level = 0;
    return map->symbols[key->first + (u32)(group * key->width + level)];
}

u8 state_mods(u8 state) {
    u8 mods = 0;
    if (state & STATE_CTRL) mods |= MOD_CTRL;
    if (state & STATE_ALT) mods |= MOD_ALT;
    if (state & STATE_SHIFT) mods |= MOD_SHIFT;
    if (state & STATE_SUPER) mods |= MOD_SUPER;
    return mods;
}

// ---- keys for shortcuts

// The numbers in this file that start with 0xFF are X11's symbols for keys, from keysymdef.h.
enum {
    SYMBOL_KEYPAD_FIRST = 0xFF80,
    SYMBOL_KEYPAD_LAST = 0xFFBD,
    SYMBOL_F1 = 0xFFBE,
    SYMBOL_F12 = 0xFFC9,
};

static const struct {
    u16 symbol, key;
} SPECIAL_KEYS[] = {
    {0xFF08, KEY_BACKSPACE},
    {0xFF09, KEY_TAB},
    {0xFE20, KEY_TAB},
    {0xFF0D, KEY_ENTER},
    {0xFF1B, KEY_ESCAPE},
    {0xFFFF, KEY_DELETE},
    {0xFF63, KEY_INSERT},
    {0xFF50, KEY_HOME},
    {0xFF51, KEY_LEFT},
    {0xFF52, KEY_UP},
    {0xFF53, KEY_RIGHT},
    {0xFF54, KEY_DOWN},
    {0xFF55, KEY_PAGE_UP},
    {0xFF56, KEY_PAGE_DOWN},
    {0xFF57, KEY_END},
    // The number pad with Num Lock off.
    {0xFF8D, KEY_ENTER},
    {0xFF95, KEY_HOME},
    {0xFF96, KEY_LEFT},
    {0xFF97, KEY_UP},
    {0xFF98, KEY_RIGHT},
    {0xFF99, KEY_DOWN},
    {0xFF9A, KEY_PAGE_UP},
    {0xFF9B, KEY_PAGE_DOWN},
    {0xFF9C, KEY_END},
    {0xFF9E, KEY_INSERT},
    {0xFF9F, KEY_DELETE},
};

static int symbol_key(u32 symbol) {
    if (symbol >= SYMBOL_F1 && symbol <= SYMBOL_F12) return KEY_F1 + (int)(symbol - SYMBOL_F1);
    for (size_t i = 0; i < COUNT(SPECIAL_KEYS); i++)
        if (SPECIAL_KEYS[i].symbol == symbol) return SPECIAL_KEYS[i].key;
    u32 c = symbol_char(symbol);
    return c >= ' ' && c < 0x7F ? to_upper((int)c) : KEY_NONE;
}

static bool is_keypad(u32 symbol) {
    return symbol >= SYMBOL_KEYPAD_FIRST && symbol <= SYMBOL_KEYPAD_LAST;
}

// What the key says on a US keyboard, for layouts that have no Latin letters.
static int us_key(u8 keycode) {
    enum { KEYCODE_OF_1 = 10 };
    static const char US[] = "1234567890-=\0\0QWERTYUIOP[]\0\0ASDFGHJKL;'`\0\\ZXCVBNM,./";
    if (keycode < KEYCODE_OF_1 || keycode - KEYCODE_OF_1 >= (int)sizeof US) return KEY_NONE;
    return US[keycode - KEYCODE_OF_1];
}

int keymap_key(const Keymap *map, u8 keycode, u8 state, int group) {
    u32 typed = keymap_symbol(map, keycode, state, group);
    if (is_keypad(typed)) return symbol_key(typed);

    int on_us = us_key(keycode);
    // French digits need Shift, but the key still is the digit.
    if (is_digit(on_us) && keymap_symbol(map, keycode, STATE_SHIFT, group) == (u32)on_us)
        return on_us;

    // The layout in use first, then the person's others.
    int groups = map->keys[keycode].groups;
    for (int i = 0; i < groups; i++) {
        int key = symbol_key(keymap_symbol(map, keycode, 0, group + i));
        if (key) return key;
    }
    return on_us;
}

u8 keymap_find(const Keymap *map, int key) {
    enum { FIRST_KEYCODE = 8 };
    for (int code = FIRST_KEYCODE; code < 256; code++) {
        if (!map->keys[code].groups || is_keypad(keymap_symbol(map, (u8)code, 0, 0))) continue;
        if (keymap_key(map, (u8)code, 0, 0) == key) return (u8)code;
    }
    return 0;
}
