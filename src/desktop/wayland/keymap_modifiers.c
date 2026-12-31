// See keymap_modifiers.h.
#include "keymap_modifiers.h"

enum { REAL_MODIFIERS = 8 };

static Modifiers virtual_bit(size_t i) {
    return 1u << (REAL_MODIFIERS + i);
}

Modifiers modifier_named(VirtualModifiers *v, const Token *name) {
    static const char *const REAL[REAL_MODIFIERS] = {"Shift", "Lock", "Control", "Mod1",
                                                     "Mod2",  "Mod3", "Mod4",    "Mod5"};
    for (u32 i = 0; i < REAL_MODIFIERS; i++)
        if (token_is(name, REAL[i])) return 1u << i;
    if (token_is(name, "none") || token_is(name, "None")) return 0;
    for (size_t i = 0; i < v->count; i++)
        if (token_is(name, v->at[i].name)) return virtual_bit(i);
    if (v->count == COUNT(v->at)) return 0;
    VirtualModifier *new = &v->at[v->count];
    if (name->len >= sizeof new->name) return 0;
    copy_token(new->name, sizeof new->name, name);
    return virtual_bit(v->count++);
}

Modifiers read_modifiers(Words *w, VirtualModifiers *v) {
    Modifiers mods = 0;
    do {
        if (w->token.kind != TOKEN_WORD) break;
        mods |= modifier_named(v, &w->token);
        next_token(w);
    } while (accept_sign(w, '+'));
    return mods;
}

void read_virtual_modifiers(Words *w, VirtualModifiers *v) {
    do {
        if (w->token.kind != TOKEN_WORD) break;
        Modifiers bit = modifier_named(v, &w->token);
        next_token(w);
        if (!accept_sign(w, '=')) continue;
        int real = number_here(w);
        for (size_t i = 0; i < v->count && real >= 0; i++)
            if (bit == virtual_bit(i)) v->at[i].real |= (u8)real;
        next_token(w);
    } while (accept_sign(w, ','));
    skip_statement(w);
}

bool to_real_modifiers(const VirtualModifiers *v, Modifiers mods, u8 *real) {
    bool known = true;
    *real = (u8)mods;
    for (size_t i = 0; i < v->count; i++) {
        if (!(mods & virtual_bit(i))) continue;
        *real |= v->at[i].real;
        known = known && v->at[i].real;
    }
    return known;
}
