// Reads a keyboard layout in the text form of the X Keyboard extension, which compositors send:
//
//     xkb_keymap {
//         xkb_keycodes { <AD01> = 24; ... };
//         xkb_types    { type "ALPHABETIC" { modifiers = Shift+Lock; map[Shift] = Level2; ... }; };
//         xkb_symbols  { key <AD01> { [ q, Q ] }; modifier_map Shift { <LFSH> }; ... };
//     };
//
// Only what decides which symbol a key gives is read: the keycodes' names, the types (which
// modifiers pick which level), the symbols, and which modifier each key is.
#include "keymap_modifiers.h"
#include "wayland.h"
#include "base/text.h"
#include <stdlib.h>
#include <string.h>

enum {
    KEYS = 256,
    GROUPS = 4,
    SYMBOLS_PER_KEY = GROUPS * KEYMAP_LEVELS,
    MOST_TYPES = 255,
    MOST_TYPE_ENTRIES = 32,
};

typedef struct {
    Modifiers mods;
    u8 level;
} TypeEntry;
typedef struct {
    char name[32];
    Modifiers mods;
    TypeEntry entries[MOST_TYPE_ENTRIES];
    size_t count;
} Type;

typedef struct {
    Words words;
    char key_names[KEYS][8];
    VirtualModifiers virtual;
    Type types[MOST_TYPES];
    size_t type_count;
    KeyInfo keys[KEYS];
    // SYMBOLS_PER_KEY for each key.
    u32 *symbols;
    // Which real modifiers each key is.
    u8 modifier_map[KEYS];
} Reader;

static bool at_block_end(const Words *w) {
    return at_end(w) || at_sign(w, '}');
}

// ---- modifiers

// What the keys with one of these symbols are, by the modifier map.
static u8 modifiers_of_symbols(const Reader *r, u32 first, u32 last) {
    u8 found = 0;
    for (size_t k = 0; k < KEYS; k++) {
        const KeyInfo *key = &r->keys[k];
        for (u32 i = 0; i < (u32)key->groups * key->width; i++) {
            u32 symbol = r->symbols[key->first + i];
            if (symbol >= first && symbol <= last) found |= r->modifier_map[k];
        }
    }
    return found;
}

// A virtual modifier without a number stands for whatever the keys are that carry its symbols, and
// for the usual one where no key does.
static void resolve_virtual_modifiers(Reader *r) {
    static const struct {
        const char *name;
        // From one symbol to the other: ISO_Level3_Shift to _Lock, for example.
        u16 first, last;
        u8 usual;
    } CARRIERS[] = {
        {"LevelThree", 0xFE03, 0xFE05, 1 << 7},
        {"NumLock", SYMBOL_NUM_LOCK, SYMBOL_NUM_LOCK, 1 << 4},
        {"Alt", 0xFFE9, 0xFFEA, STATE_ALT},
        {"Meta", 0xFFE7, 0xFFE8, STATE_ALT},
        {"Super", 0xFFEB, 0xFFEC, STATE_SUPER},
        {"Hyper", 0xFFED, 0xFFEE, STATE_SUPER},
        {"LevelFive", 0xFE11, 0xFE13, 1 << 5},
        {"AltGr", 0xFF7E, 0xFF7E, 1 << 7},
    };
    for (size_t i = 0; i < r->virtual.count; i++) {
        VirtualModifier *virtual = &r->virtual.at[i];
        for (size_t c = 0; c < COUNT(CARRIERS) && !virtual->real; c++) {
            if (!str_eq(virtual->name, CARRIERS[c].name)) continue;
            virtual->real = modifiers_of_symbols(r, CARRIERS[c].first, CARRIERS[c].last);
            if (!virtual->real) virtual->real = CARRIERS[c].usual;
        }
    }
}

// ---- keycodes

// -1 when there is no such key.
static int find_key(const Reader *r, const Token *name) {
    if (name->kind != TOKEN_KEY || !name->len) return -1;
    for (int k = 0; k < KEYS; k++)
        if (token_is(name, r->key_names[k])) return k;
    return -1;
}

static void read_keycodes(Reader *r) {
    Words *w = &r->words;
    while (!at_block_end(w)) {
        Token name = w->token;
        next_token(w);
        if (name.kind == TOKEN_KEY && accept_sign(w, '=')) {
            int keycode = number_here(w);
            if (keycode >= 0 && keycode < KEYS && name.len < sizeof r->key_names[0])
                copy_token(r->key_names[keycode], sizeof r->key_names[0], &name);
        }
        skip_statement(w);
    }
}

// ---- types

// "Level2" or "Group2" after that word, or 2 alone.
static int read_numbered(Words *w, const char *word) {
    size_t len = strlen(word);
    bool named = w->token.kind == TOKEN_WORD && w->token.len > len
                 && !memcmp(w->token.at, word, len);
    int n = named ? atoi(w->token.at + len) : number_here(w);
    next_token(w);
    return n;
}

// map[Shift+Lock] = Level2; after the "map".
static void read_type_entry(Reader *r, Type *type) {
    Words *w = &r->words;
    if (!accept_sign(w, '[')) return;
    Modifiers mods = read_modifiers(w, &r->virtual);
    if (!accept_sign(w, ']') || !accept_sign(w, '=')) return;
    if (w->token.kind != TOKEN_WORD) return;
    int level = read_numbered(w, "Level");
    if (level < 1 || level > KEYMAP_LEVELS || type->count == MOST_TYPE_ENTRIES) return;
    type->entries[type->count++] = (TypeEntry){.mods = mods, .level = (u8)(level - 1)};
}

static void read_type(Reader *r) {
    Words *w = &r->words;
    if (w->token.kind != TOKEN_STRING || r->type_count == MOST_TYPES) return;
    Type *type = &r->types[r->type_count++];
    copy_token(type->name, sizeof type->name, &w->token);
    next_token(w);
    if (!accept_sign(w, '{')) return;
    while (!at_block_end(w)) {
        if (accept_word(w, "modifiers")) {
            if (accept_sign(w, '=')) type->mods = read_modifiers(w, &r->virtual);
        } else if (accept_word(w, "map")) {
            read_type_entry(r, type);
        }
        skip_statement(w);
    }
    accept_sign(w, '}');
}

static void read_types(Reader *r) {
    Words *w = &r->words;
    while (!at_block_end(w)) {
        if (accept_word(w, "virtual_modifiers")) {
            read_virtual_modifiers(w, &r->virtual);
            continue;
        }
        if (accept_word(w, "type")) read_type(r);
        skip_statement(w);
    }
}

// The first one when there is no such type.
static u8 find_type(const Reader *r, const char *name) {
    for (size_t i = 0; i < r->type_count; i++)
        if (str_eq(r->types[i].name, name)) return (u8)i;
    return 0;
}

// ---- symbols

typedef struct {
    u32 symbols[GROUPS][KEYMAP_LEVELS];
    int levels[GROUPS];
    int groups;
    // Empty where the layout doesn't name one.
    char type[GROUPS][32];
} Key;

// [ a, A, {x, y} ] after the first bracket. Of several symbols at once the first counts.
static void read_symbol_list(Words *w, Key *key, int group) {
    int level = 0;
    do {
        bool several = accept_sign(w, '{');
        if (w->token.kind == TOKEN_WORD && level < KEYMAP_LEVELS)
            key->symbols[group][level++] = symbol_from_name(w->token.at, w->token.len);
        while (w->token.kind == TOKEN_WORD || (several && at_sign(w, ',')))
            next_token(w);
        if (several) accept_sign(w, '}');
    } while (accept_sign(w, ','));
    accept_sign(w, ']');
    key->levels[group] = MAX(level, 1);
    key->groups = MAX(key->groups, group + 1);
}

// [Group2] or [2], counted from 0; -1 when there is none.
static int read_group(Words *w) {
    if (!accept_sign(w, '[')) return -1;
    int group = read_numbered(w, "Group");
    accept_sign(w, ']');
    return CLAMP(group, 1, GROUPS) - 1;
}

// type[Group1] = "ALPHABETIC", after the first word. Without a group it is for all of them.
static void read_type_of_key(Words *w, Key *key) {
    int group = read_group(w);
    accept_sign(w, '=');
    if (w->token.kind != TOKEN_STRING) return;
    for (int g = 0; g < GROUPS; g++)
        if (group < 0 || g == group) copy_token(key->type[g], sizeof key->type[g], &w->token);
}

// symbols[Group1] = [ q, Q ], after the first word.
static void read_symbols_of_key(Words *w, Key *key) {
    int group = read_group(w);
    accept_sign(w, '=');
    if (accept_sign(w, '[')) read_symbol_list(w, key, MAX(group, 0));
}

// Up to the comma that ends this part of a key.
static void skip_part(Words *w) {
    for (int depth = 0; !at_end(w); next_token(w)) {
        bool opens = at_sign(w, '[') || at_sign(w, '{') || at_sign(w, '(');
        bool closes = at_sign(w, ']') || at_sign(w, '}') || at_sign(w, ')');
        if (!depth && (closes || at_sign(w, ',') || at_sign(w, ';'))) return;
        depth += opens - closes;
    }
}

static void read_key(Words *w, Key *key) {
    // Lists without a group are for one after the other.
    int lists = 0;
    do {
        if (lists < GROUPS && accept_sign(w, '['))
            read_symbol_list(w, key, lists++);
        else if (accept_word(w, "type"))
            read_type_of_key(w, key);
        else if (accept_word(w, "symbols"))
            read_symbols_of_key(w, key);
        skip_part(w);
    } while (accept_sign(w, ','));
}

static void store_key(Reader *r, int keycode, const Key *key) {
    KeyInfo info = {.groups = (u8)key->groups, .first = (u32)keycode * SYMBOLS_PER_KEY};
    for (int g = 0; g < key->groups; g++)
        info.width = (u8)MAX(info.width, key->levels[g]);
    for (int g = 0; g < key->groups; g++) {
        const char *type = key->type[g];
        if (!type[0]) type = guess_key_type(key->symbols[g], key->levels[g]);
        info.type[g] = find_type(r, type);
        memcpy(r->symbols + info.first + g * info.width, key->symbols[g], info.width * sizeof(u32));
    }
    r->keys[keycode] = info;
}

// key <AD01> { [ q, Q ] }; after the first word.
static void read_key_statement(Reader *r) {
    Words *w = &r->words;
    int keycode = find_key(r, &w->token);
    if (keycode < 0) return;
    Key key = {0};
    next_token(w);
    if (accept_sign(w, '{')) read_key(w, &key);
    store_key(r, keycode, &key);
    accept_sign(w, '}');
}

// modifier_map Shift { <LFSH>, <RTSH> }; after the first word.
static void read_modifier_map(Reader *r) {
    Words *w = &r->words;
    Modifiers mod = w->token.kind == TOKEN_WORD ? modifier_named(&r->virtual, &w->token) : 0;
    next_token(w);
    if (!accept_sign(w, '{')) return;
    for (; !at_block_end(w); next_token(w)) {
        int keycode = find_key(r, &w->token);
        if (keycode >= 0) r->modifier_map[keycode] |= (u8)mod;
    }
    accept_sign(w, '}');
}

static void read_symbols(Reader *r) {
    Words *w = &r->words;
    while (!at_block_end(w)) {
        if (accept_word(w, "key"))
            read_key_statement(r);
        else if (accept_word(w, "modifier_map"))
            read_modifier_map(r);
        skip_statement(w);
    }
}

// ---- the whole

// Steps into a section if it is the one with this name: xkb_types "complete" { ...
static bool enter_section(Words *w, const char *name) {
    if (!accept_word(w, name)) return false;
    if (w->token.kind == TOKEN_STRING) next_token(w);
    return accept_sign(w, '{');
}

static void read_layout(Reader *r) {
    Words *w = &r->words;
    accept_word(w, "xkb_keymap");
    if (w->token.kind == TOKEN_STRING) next_token(w);
    accept_sign(w, '{');
    while (!at_block_end(w)) {
        if (enter_section(w, "xkb_keycodes"))
            read_keycodes(r);
        else if (enter_section(w, "xkb_types"))
            read_types(r);
        else if (enter_section(w, "xkb_symbols"))
            read_symbols(r);
        accept_sign(w, '}');
        skip_statement(w);
    }
}

// An entry whose modifiers stand for nothing can never apply.
static KeyType finished_type(const Reader *r, const Type *from, Arena *a) {
    KeyLevel *levels = NEW_ARRAY(a, KeyLevel, from->count);
    KeyType type = {.at = levels};
    to_real_modifiers(&r->virtual, from->mods, &type.mods);
    for (size_t i = 0; i < from->count; i++) {
        KeyLevel level = {.level = from->entries[i].level};
        if (to_real_modifiers(&r->virtual, from->entries[i].mods, &level.mods))
            levels[type.count++] = level;
    }
    return type;
}

static void finish_keymap(const Reader *r, Keymap *map) {
    KeyType *types = NEW_ARRAY(&map->arena, KeyType, r->type_count);
    for (size_t i = 0; i < r->type_count; i++)
        types[i] = finished_type(r, &r->types[i], &map->arena);
    map->types = types;
    map->type_count = r->type_count;
    memcpy(map->keys, r->keys, sizeof map->keys);
    map->symbols = r->symbols;
    map->symbol_count = KEYS * SYMBOLS_PER_KEY;
    for (size_t k = 0; k < KEYS; k++)
        if (r->keys[k].groups && r->symbols[r->keys[k].first] == SYMBOL_NUM_LOCK)
            map->num_lock = r->modifier_map[k];
}

bool wayland_keymap_read(Keymap *map, const char *text) {
    arena_release(&map->arena);
    *map = (Keymap){0};
    Arena a = {0};
    Reader *r = NEW(&a, Reader);
    r->words = words_of(text);
    r->symbols = NEW_ARRAY(&map->arena, u32, KEYS * SYMBOLS_PER_KEY);
    read_layout(r);
    resolve_virtual_modifiers(r);
    finish_keymap(r, map);
    arena_release(&a);
    for (size_t k = 0; k < KEYS; k++)
        if (map->keys[k].groups) return true;
    return false;
}
