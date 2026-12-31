// The keyboard layout as the X Keyboard extension sends it: its answer to GetMap.
#include "x11.h"
#include "base/arena.h"
#include <string.h>

// All parts of a layout, of which we ask for the first two and the modifier map. Those that come
// follow the header in this order.
typedef struct {
    X_REPLY_HEADER;
    u16 unused;
    u8 min_key_code, max_key_code;
    u16 present;
    u8 first_type, n_types, total_types;
    u8 first_key_sym;
    u16 total_syms;
    u8 n_key_syms;
    u8 first_key_action;
    u16 total_actions;
    u8 n_key_actions;
    u8 first_key_behavior, n_key_behaviors, total_key_behaviors;
    u8 first_key_explicit, n_key_explicit, total_key_explicit;
    u8 first_mod_map_key, n_mod_map_keys, total_mod_map_keys;
    u8 first_v_mod_map_key, n_v_mod_map_keys, total_v_mod_map_keys;
    u8 unused2;
    u16 virtual_mods;
} GetMapReply;

// Followed by its entries, and where `preserve` is set by as many ModDef that say which modifiers
// stay in force.
typedef struct {
    u8 mask, real_mods;
    u16 virtual_mods;
    u8 num_levels, n_map_entries, preserve, unused;
} KeyTypeHeader;
typedef struct {
    u8 active, mods_mask, level, real_mods;
    u16 virtual_mods, unused;
} KeyTypeEntry;
enum { MOD_DEF_SIZE = 4 };

// Followed by its symbols.
typedef struct {
    u8 type_index[4];
    // The number of groups in the lower half.
    u8 group_info, width;
    u16 n_syms;
} KeySymsHeader;

typedef struct {
    u8 key_code, mods;
} ModMapEntry;

typedef struct {
    const u8 *at;
    size_t left;
} Input;

// The next `n` bytes, NULL when there are not that many.
static const u8 *take(Input *in, size_t n) {
    if (in->left < n) return NULL;
    const u8 *p = in->at;
    in->at += n;
    in->left -= n;
    return p;
}

static bool take_copy(Input *in, void *out, size_t size) {
    const u8 *p = take(in, size);
    if (p) memcpy(out, p, size);
    return p;
}

static bool read_type(Keymap *map, Input *in, KeyType *out) {
    KeyTypeHeader head;
    if (!take_copy(in, &head, sizeof head)) return false;
    KeyLevel *levels = NEW_ARRAY(&map->arena, KeyLevel, head.n_map_entries);
    u8 count = 0;
    for (int i = 0; i < head.n_map_entries; i++) {
        KeyTypeEntry entry;
        if (!take_copy(in, &entry, sizeof entry)) return false;
        if (entry.active)
            levels[count++] = (KeyLevel){.mods = entry.mods_mask, .level = entry.level};
    }
    if (head.preserve && !take(in, (size_t)head.n_map_entries * MOD_DEF_SIZE)) return false;
    *out = (KeyType){.mods = head.mask, .count = count, .at = levels};
    return true;
}

static bool read_types(Keymap *map, Input *in, size_t count) {
    KeyType *types = NEW_ARRAY(&map->arena, KeyType, count);
    for (size_t i = 0; i < count; i++)
        if (!read_type(map, in, &types[i])) return false;
    map->types = types;
    map->type_count = count;
    return true;
}

static bool read_symbols(Keymap *map, Input *in, const GetMapReply *r) {
    enum { MOST_GROUPS = 4 };
    u32 *symbols = NEW_ARRAY(&map->arena, u32, r->total_syms);
    size_t used = 0;
    for (size_t i = 0; i < r->n_key_syms; i++) {
        size_t key = r->first_key_sym + i;
        KeySymsHeader head;
        if (key >= COUNT(map->keys) || !take_copy(in, &head, sizeof head)) return false;
        int groups = head.group_info & 15;
        if (groups > MOST_GROUPS || groups * head.width > head.n_syms
            || used + head.n_syms > r->total_syms)
            return false;
        if (!take_copy(in, symbols + used, (size_t)head.n_syms * 4)) return false;
        map->keys[key] = (KeyInfo){.type = {head.type_index[0], head.type_index[1],
                                            head.type_index[2], head.type_index[3]},
                                   .groups = (u8)groups,
                                   .width = head.width,
                                   .first = (u32)used};
        used += head.n_syms;
    }
    map->symbols = symbols;
    map->symbol_count = used;
    return true;
}

// Which modifier the Num Lock key switches.
static void find_num_lock(Keymap *map, Input *in, size_t entries) {
    for (size_t i = 0; i < entries; i++) {
        ModMapEntry entry;
        if (!take_copy(in, &entry, sizeof entry)) return;
        const KeyInfo *key = &map->keys[entry.key_code];
        if (key->groups && key->width && map->symbols[key->first] == SYMBOL_NUM_LOCK)
            map->num_lock = entry.mods;
    }
}

bool x11_keymap_read(Keymap *map, const u8 *reply, size_t len) {
    arena_release(&map->arena);
    *map = (Keymap){0};
    GetMapReply r;
    Input in = {reply, len};
    if (!take_copy(&in, &r, sizeof r)) return false;
    if (!read_types(map, &in, r.n_types) || !read_symbols(map, &in, &r)) {
        memset(map->keys, 0, sizeof map->keys);
        return false;
    }
    find_num_lock(map, &in, r.total_mod_map_keys);
    return true;
}
