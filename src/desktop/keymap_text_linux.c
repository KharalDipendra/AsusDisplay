// Reads a keyboard layout in the text form of the X Keyboard extension, which Wayland compositors
// send. Only what decides which symbol a key gives is read: the keycodes' names, the types (which
// modifiers pick which level), the symbols and which modifier each key is.
#include "base/text.h"
#include "desktop/wayland/wayland.h"
#include <stdlib.h>
#include <string.h>

enum {
    MAX_TYPES = 255,
    MAX_LEVELS = 8,
    MAX_GROUPS = 4,
    MAX_ENTRIES = 32,
    MAX_VIRTUAL = 24,
    KEYS = 256,
    SYMBOLS_PER_KEY = MAX_GROUPS * MAX_LEVELS
};

// A set of modifiers while reading: the 8 real ones, then one bit for each virtual one in the order
// that their names turned up.
typedef struct {
    u32 mods;
    u8 level;
} Entry;
typedef struct {
    char name[32];
    u32 mods;
    Entry entries[MAX_ENTRIES];
    size_t count;
} Type;
typedef struct {
    char name[8];
} KeyName;

typedef enum {
    T_END,
    T_WORD,
    T_STRING,
    T_KEY,
    T_SIGN
} TokenKind; // T_KEY is a name in angle brackets
typedef struct {
    TokenKind kind;
    const char *at;
    size_t len;
} Token;

typedef struct {
    const char *at;
    Token t; // the one being looked at
    KeyName names[KEYS];
    Type *types;
    size_t type_count;
    char virtual_names[MAX_VIRTUAL][24];
    u8 virtual_mods[MAX_VIRTUAL]; // the real modifiers that each stands for
    size_t virtual_count;
    Keymap *map;
    u32 *symbols;
    u8 key_mods[KEYS]; // what the modifier map says of each key
} Reader;

// ---- words

static bool in_word(int c) {
    return is_digit(c) || (to_upper(c) >= 'A' && to_upper(c) <= 'Z') || c == '_' || c == '+'
           || c == '-';
}

static const char *skip_blanks(const char *p) {
    for (;;) {
        p += strspn(p, " \t\r\n");
        if (p[0] != '#' && (p[0] != '/' || p[1] != '/')) return p;
        p += strcspn(p, "\n");
    }
}

static void next(Reader *r) {
    const char *p = r->at = skip_blanks(r->at);
    char end = *p == '"' ? '"' : *p == '<' ? '>' : 0;
    r->t = (Token){.kind = T_SIGN, .at = p, .len = 1};
    if (!*p) {
        r->t = (Token){.kind = T_END, .at = p};
    } else if (end) {
        const char *close = strchr(p + 1, end);
        size_t len = close ? (size_t)(close - p - 1) : strlen(p + 1);
        r->t = (Token){end == '"' ? T_STRING : T_KEY, p + 1, len};
        r->at = p + 1 + len + (close != NULL);
        return;
    } else if (in_word(*p) && *p != '+') { // a + on its own joins modifiers
        size_t len = 1;
        while (in_word(p[len]) && p[len] != '+')
            len++;
        r->t = (Token){T_WORD, p, len};
    }
    r->at += r->t.len;
}

static bool is_text(const Token *t, const char *s) {
    return t->len == strlen(s) && !memcmp(t->at, s, t->len);
}
static bool is_word(const Reader *r, const char *s) {
    return r->t.kind == T_WORD && is_text(&r->t, s);
}
static bool is_sign(const Reader *r, char c) {
    return r->t.kind == T_SIGN && r->t.at[0] == c;
}
static bool accept(Reader *r, char c) {
    if (!is_sign(r, c)) return false;
    next(r);
    return true;
}

static int number(const Reader *r) { // decimal or 0x, -1 for anything else
    if (r->t.kind != T_WORD || !is_digit(r->t.at[0])) return -1;
    unsigned long value = strtoul(r->t.at, NULL, 0);
    return value > 0xFFFFFF ? -1 : (int)value;
}

// Past the end of a statement, or up to the end of the block in braces that it is in.
static void skip_statement(Reader *r) {
    for (int depth = 0; r->t.kind != T_END && (depth || !is_sign(r, '}')); next(r)) {
        if (!depth && accept(r, ';')) return;
        depth += is_sign(r, '{') - is_sign(r, '}');
    }
}

static void copy_token(char *out, size_t size, const Token *t) {
    size_t len = MIN(t->len, size - 1);
    memcpy(out, t->at, len);
    out[len] = 0;
}

// ---- modifiers

static const char *const REAL_MODS[8] = {"Shift", "Lock", "Control", "Mod1",
                                         "Mod2",  "Mod3", "Mod4",    "Mod5"};

static u32 modifier(Reader *r, const Token *t) {
    for (u32 i = 0; i < COUNT(REAL_MODS); i++)
        if (is_text(t, REAL_MODS[i])) return 1u << i;
    if (is_text(t, "none") || is_text(t, "None")) return 0;
    for (size_t i = 0; i < r->virtual_count; i++)
        if (is_text(t, r->virtual_names[i])) return 1u << (8 + i);
    if (r->virtual_count == MAX_VIRTUAL || t->len >= sizeof r->virtual_names[0]) return 0;
    copy_token(r->virtual_names[r->virtual_count], sizeof r->virtual_names[0], t);
    return 1u << (8 + r->virtual_count++);
}

static u32 read_modifiers(Reader *r) { // Shift+LevelThree
    u32 mods = 0;
    do {
        if (r->t.kind != T_WORD) break;
        mods |= modifier(r, &r->t);
        next(r);
    } while (accept(r, '+'));
    return mods;
}

static void read_virtual_modifiers(Reader *r) { // virtual_modifiers NumLock, Alt=0x8;
    do {
        if (r->t.kind != T_WORD) break;
        u32 bits = modifier(r, &r->t);
        next(r);
        if (!accept(r, '=')) continue;
        int real = number(r);
        for (size_t i = 0; i < r->virtual_count && real >= 0; i++)
            if (bits == 1u << (8 + i)) r->virtual_mods[i] |= (u8)real;
        next(r);
    } while (accept(r, ','));
    skip_statement(r);
}

// What the keys that carry one of these symbols are, by the modifier map.
static u8 modifiers_of_symbols(const Reader *r, u16 first, u16 last) {
    u8 found = 0;
    for (size_t k = 0; k < KEYS; k++) {
        const KeyInfo *key = &r->map->keys[k];
        for (u32 s = 0; r->key_mods[k] && s < (u32)key->groups * key->width; s++) {
            u32 symbol = r->symbols[key->first + s];
            if (symbol >= first && symbol <= last) found |= r->key_mods[k];
        }
    }
    return found;
}

// Which real modifier a virtual one stands for: whatever the keys are that carry its symbols. The
// usual ones where no key does.
static void resolve_virtual(Reader *r) {
    static const struct {
        const char *name;
        u16 first, last;
        u8 usual;
    } CARRIERS[] = {
        {"LevelThree", 0xFE03, 0xFE05, 0x80}, {"NumLock", 0xFF7F, 0xFF7F, 0x10},
        {"Alt", 0xFFE9, 0xFFEA, 8},           {"Meta", 0xFFE7, 0xFFE8, 8},
        {"Super", 0xFFEB, 0xFFEC, 0x40},      {"Hyper", 0xFFED, 0xFFEE, 0x40},
        {"LevelFive", 0xFE11, 0xFE13, 0x20},  {"AltGr", 0xFF7E, 0xFF7E, 0x80},
    };
    for (size_t i = 0; i < r->virtual_count; i++) {
        for (size_t c = 0; c < COUNT(CARRIERS) && !r->virtual_mods[i]; c++) {
            if (!str_eq(r->virtual_names[i], CARRIERS[c].name)) continue;
            u8 found = modifiers_of_symbols(r, CARRIERS[c].first, CARRIERS[c].last);
            r->virtual_mods[i] = found ? found : CARRIERS[c].usual;
        }
    }
}

static u8 real_modifiers(const Reader *r, u32 mods, bool *known) {
    u8 real = (u8)mods;
    for (size_t i = 0; i < r->virtual_count; i++) {
        if (!(mods >> (8 + i) & 1)) continue;
        real |= r->virtual_mods[i];
        if (!r->virtual_mods[i]) *known = false;
    }
    return real;
}

// ---- keycodes

static int find_key(const Reader *r, const Token *t) {
    for (int k = 0; k < KEYS; k++)
        if (t->kind == T_KEY && r->names[k].name[0] && is_text(t, r->names[k].name)) return k;
    return -1;
}

static void read_keycodes(Reader *r) {
    while (r->t.kind != T_END && !is_sign(r, '}')) {
        Token name = r->t;
        next(r);
        if (name.kind == T_KEY && accept(r, '=')) {
            int code = number(r);
            if (code >= 0 && code < KEYS && name.len < sizeof r->names[0].name)
                copy_token(r->names[code].name, sizeof r->names[0].name, &name);
        }
        skip_statement(r);
    }
}

// ---- types

static int read_level(Reader *r) { // Level2, or 2; counted from 0
    if (r->t.kind != T_WORD) return -1;
    int level = r->t.len > 5 && !memcmp(r->t.at, "Level", 5) ? atoi(r->t.at + 5) : number(r);
    next(r);
    return level >= 1 && level <= MAX_LEVELS ? level - 1 : -1;
}

static void read_type(Reader *r, Type *type) {
    while (r->t.kind != T_END && !is_sign(r, '}')) {
        bool modifiers = is_word(r, "modifiers"), map = is_word(r, "map");
        if (modifiers || map) next(r);
        if (modifiers && accept(r, '=')) type->mods = read_modifiers(r);
        if (map && accept(r, '[')) {
            u32 mods = read_modifiers(r);
            int level = accept(r, ']') && accept(r, '=') ? read_level(r) : -1;
            if (level >= 0 && type->count < MAX_ENTRIES)
                type->entries[type->count++] = (Entry){mods, (u8)level};
        }
        skip_statement(r);
    }
}

static void read_types(Reader *r) {
    while (r->t.kind != T_END && !is_sign(r, '}')) {
        if (is_word(r, "virtual_modifiers")) {
            next(r);
            read_virtual_modifiers(r);
            continue;
        }
        bool type = is_word(r, "type");
        if (type) next(r);
        if (type && r->t.kind == T_STRING && r->type_count < MAX_TYPES) {
            Type *t = &r->types[r->type_count++];
            copy_token(t->name, sizeof t->name, &r->t);
            next(r);
            if (accept(r, '{')) read_type(r, t);
            accept(r, '}');
        }
        skip_statement(r);
    }
}

static int find_type(const Reader *r, const char *name) {
    for (size_t i = 0; i < r->type_count; i++)
        if (str_eq(r->types[i].name, name)) return (int)i;
    return 0;
}

// Small and capital letters lie in Unicode in blocks, or by turns.
typedef enum { NO_CASE, SMALL, CAPITAL, EVEN_CAPITAL, ODD_CAPITAL } LetterCase;
static const struct {
    u16 first, last;
    u8 letter_case;
} LETTERS[] = {
    {'A', 'Z', CAPITAL},          {'a', 'z', SMALL},
    {0xC0, 0xD6, CAPITAL},        {0xD8, 0xDE, CAPITAL},
    {0xDF, 0xF6, SMALL},          {0xF8, 0xFF, SMALL},
    {0x100, 0x12F, EVEN_CAPITAL}, {0x132, 0x137, EVEN_CAPITAL},
    {0x139, 0x148, ODD_CAPITAL},  {0x14A, 0x177, EVEN_CAPITAL},
    {0x178, 0x178, CAPITAL},      {0x179, 0x17E, ODD_CAPITAL},
    {0x17F, 0x17F, SMALL},        {0x18F, 0x18F, CAPITAL},
    {0x1A0, 0x1A5, EVEN_CAPITAL}, {0x1AF, 0x1B0, ODD_CAPITAL},
    {0x1B7, 0x1B7, CAPITAL},      {0x1CD, 0x1DC, ODD_CAPITAL},
    {0x1DE, 0x1EF, EVEN_CAPITAL}, {0x1F8, 0x233, EVEN_CAPITAL},
    {0x259, 0x259, SMALL},        {0x292, 0x292, SMALL},
    {0x386, 0x38F, CAPITAL},      {0x391, 0x3AB, CAPITAL},
    {0x3AC, 0x3AF, SMALL},        {0x3B1, 0x3C1, SMALL},
    {0x3C3, 0x3CE, SMALL},        {0x3D8, 0x3EF, EVEN_CAPITAL},
    {0x400, 0x42F, CAPITAL},      {0x430, 0x45F, SMALL},
    {0x460, 0x4BF, EVEN_CAPITAL}, {0x4C1, 0x4CE, ODD_CAPITAL},
    {0x4D0, 0x52F, EVEN_CAPITAL}, {0x531, 0x556, CAPITAL},
    {0x561, 0x586, SMALL},        {0x1E00, 0x1E95, EVEN_CAPITAL},
    {0x1E9E, 0x1E9E, CAPITAL},    {0x1EA0, 0x1EFF, EVEN_CAPITAL},
};
static LetterCase letter_case(u32 symbol) {
    u32 c = symbol_char(symbol);
    for (size_t i = 0; i < COUNT(LETTERS); i++) {
        if (c < LETTERS[i].first || c > LETTERS[i].last) continue;
        LetterCase found = LETTERS[i].letter_case;
        return found < EVEN_CAPITAL                      ? found
               : (c % 2 == 0) == (found == EVEN_CAPITAL) ? CAPITAL
                                                         : SMALL;
    }
    return NO_CASE;
}
static bool is_letter_pair(u32 first, u32 second) {
    return letter_case(first) == SMALL && letter_case(second) == CAPITAL;
}

// Layouts leave out the type where it follows from the symbols.
static int guess_type(const Reader *r, const u32 *s, int levels) {
    bool letters = is_letter_pair(s[0], s[1]), more_letters = is_letter_pair(s[2], s[3]);
    bool keypad = (s[0] >= 0xFF80 && s[0] <= 0xFFBD) || (s[1] >= 0xFF80 && s[1] <= 0xFFBD);
    if (levels == 1) return find_type(r, "ONE_LEVEL");
    if (levels == 2) return find_type(r, letters ? "ALPHABETIC" : keypad ? "KEYPAD" : "TWO_LEVEL");
    if (levels > 4) return find_type(r, "EIGHT_LEVEL");
    if (letters)
        return find_type(r, more_letters ? "FOUR_LEVEL_ALPHABETIC" : "FOUR_LEVEL_SEMIALPHABETIC");
    return find_type(r, keypad ? "FOUR_LEVEL_KEYPAD" : "FOUR_LEVEL");
}

// ---- symbols

typedef struct {
    u32 symbols[MAX_GROUPS][MAX_LEVELS];
    int levels[MAX_GROUPS], type[MAX_GROUPS], groups;
} Key;

static void read_list(Reader *r, Key *key,
                      int group) { // [ a, A, {x, y} ]: of several symbols at once the first counts
    int level = 0;
    do {
        bool several = accept(r, '{');
        if (r->t.kind == T_WORD && level < MAX_LEVELS)
            key->symbols[group][level++] = symbol_from_name(r->t.at, r->t.len);
        while (r->t.kind == T_WORD || (several && (is_sign(r, ',') || is_sign(r, '}')))) {
            bool last = is_sign(r, '}');
            next(r);
            if (last) break;
        }
    } while (accept(r, ','));
    key->levels[group] = MAX(level, 1);
    key->groups = MAX(key->groups, group + 1);
}

static int read_group(Reader *r) { // [Group2] or [2], from 0; -1 when there is none
    if (!accept(r, '[')) return -1;
    int group = r->t.kind == T_WORD && r->t.len > 5 && !memcmp(r->t.at, "Group", 5)
                    ? atoi(r->t.at + 5)
                    : number(r);
    next(r);
    accept(r, ']');
    return CLAMP(group, 1, MAX_GROUPS) - 1;
}

static void skip_part(Reader *r) { // up to the comma that ends this part of a key
    for (int depth = 0; r->t.kind != T_END; next(r)) {
        bool opens = is_sign(r, '[') || is_sign(r, '{') || is_sign(r, '('),
             closes = is_sign(r, ']') || is_sign(r, '}') || is_sign(r, ')');
        if (!depth && (closes || is_sign(r, ',') || is_sign(r, ';'))) return;
        depth += opens - closes;
    }
}

static void read_key(Reader *r, Key *key) {
    int lists = 0; // lists without a number are for one group after the other
    do {
        bool type = is_word(r, "type"), symbols = is_word(r, "symbols");
        if (is_sign(r, '[') && lists < MAX_GROUPS) {
            next(r);
            read_list(r, key, lists++);
            accept(r, ']');
        } else if (type || symbols) {
            next(r);
            int group = read_group(r);
            accept(r, '=');
            if (type && r->t.kind == T_STRING) {
                char name[32];
                copy_token(name, sizeof name, &r->t);
                for (int g = 0; g < MAX_GROUPS; g++)
                    if (group < 0 || g == group) key->type[g] = find_type(r, name);
            } else if (symbols && accept(r, '[')) {
                read_list(r, key, MAX(group, 0));
                accept(r, ']');
            }
        }
        skip_part(r);
    } while (accept(r, ','));
}

static void store_key(Reader *r, int code, const Key *key) {
    KeyInfo info = {.groups = (u8)key->groups, .first = (u32)code * SYMBOLS_PER_KEY};
    for (int g = 0; g < key->groups; g++)
        info.width = (u8)MAX(info.width, key->levels[g]);
    for (int g = 0; g < key->groups; g++) {
        info.type[g] = (u8)(key->type[g] >= 0 ? key->type[g]
                                              : guess_type(r, key->symbols[g], key->levels[g]));
        memcpy(r->symbols + info.first + g * info.width, key->symbols[g], info.width * sizeof(u32));
    }
    r->map->keys[code] = info;
}

static void read_modifier_map(Reader *r) { // modifier_map Shift { <LFSH>, <RTSH> };
    u32 mod = r->t.kind == T_WORD ? modifier(r, &r->t) : 0;
    next(r);
    if (accept(r, '{')) {
        for (; r->t.kind != T_END && !is_sign(r, '}'); next(r)) {
            int code = find_key(r, &r->t);
            if (code >= 0) r->key_mods[code] |= (u8)mod;
        }
        accept(r, '}');
    }
    skip_statement(r);
}

static void read_symbols(Reader *r) {
    while (r->t.kind != T_END && !is_sign(r, '}')) {
        bool key_statement = is_word(r, "key"), modifier_map = is_word(r, "modifier_map");
        if (key_statement || modifier_map) next(r);
        if (modifier_map) {
            read_modifier_map(r);
            continue;
        }
        int code = key_statement ? find_key(r, &r->t) : -1;
        if (code >= 0) {
            Key key = {.type = {-1, -1, -1, -1}};
            next(r);
            if (accept(r, '{')) read_key(r, &key);
            store_key(r, code, &key);
            accept(r, '}');
        }
        skip_statement(r);
    }
}

// ---- the whole

static void finish_types(Reader *r) {
    KeyType *types = NEW_ARRAY(&r->map->arena, KeyType, r->type_count);
    for (size_t i = 0; i < r->type_count; i++) {
        const Type *from = &r->types[i];
        KeyLevel *levels = NEW_ARRAY(&r->map->arena, KeyLevel, from->count);
        bool known = true;
        types[i] = (KeyType){.mods = real_modifiers(r, from->mods, &known), .at = levels};
        for (size_t e = 0; e < from->count; e++) {
            known = true;
            KeyLevel level = {real_modifiers(r, from->entries[e].mods, &known),
                              from->entries[e].level};
            if (known) levels[types[i].count++] = level;
        }
    }
    r->map->types = types;
    r->map->type_count = r->type_count;
}

static void read_sections(Reader *r) {
    static const struct {
        const char *name;
        void (*read)(Reader *r);
    } SECTIONS[] = {
        {"xkb_keycodes", read_keycodes},
        {"xkb_types", read_types},
        {"xkb_symbols", read_symbols},
    };
    while (r->t.kind != T_END && !is_sign(r, '}')) {
        for (size_t i = 0; i < COUNT(SECTIONS); i++) {
            if (!is_word(r, SECTIONS[i].name)) continue;
            next(r);
            if (r->t.kind == T_STRING) next(r);
            if (accept(r, '{')) SECTIONS[i].read(r);
            accept(r, '}');
            break;
        }
        skip_statement(r);
    }
}

bool keymap_read_text(Keymap *map, const char *text) {
    arena_release(&map->arena);
    *map = (Keymap){0};
    Arena a = {0};
    Reader *r = NEW(&a, Reader);
    *r = (Reader){.at = text, .map = map, .types = NEW_ARRAY(&a, Type, MAX_TYPES)};
    r->symbols = NEW_ARRAY(&map->arena, u32, KEYS * SYMBOLS_PER_KEY);
    next(r);
    if (is_word(r, "xkb_keymap")) next(r);
    if (r->t.kind == T_STRING) next(r);
    accept(r, '{');
    read_sections(r);
    resolve_virtual(r);
    finish_types(r);
    map->symbols = r->symbols;
    map->symbol_count = KEYS * SYMBOLS_PER_KEY;
    bool any = false;
    for (int k = 0; k < KEYS; k++) {
        const KeyInfo *key = &map->keys[k];
        any = any || key->groups;
        if (key->groups && map->symbols[key->first] == SYM_NUM_LOCK) map->num_lock = r->key_mods[k];
    }
    arena_release(&a);
    return any;
}
