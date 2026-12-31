// System-wide shortcuts: keys grabbed on the root window, so they reach us whichever window has the
// keyboard.
#include "base/error.h"
#include "desktop/desktop_linux.h"

typedef struct {
    int id, key;
    u8 mods, keycode;
    bool down;
} Shortcut;
static Shortcut shortcuts[64];
static size_t shortcut_count;

static u8 server_state(u8 mods) {
    return (u8)((mods & MOD_CTRL ? STATE_CTRL : 0) | (mods & MOD_ALT ? STATE_ALT : 0)
                | (mods & MOD_SHIFT ? STATE_SHIFT : 0) | (mods & MOD_SUPER ? STATE_SUPER : 0));
}

// A grab only fires for exactly these modifiers, so each lock key needs its own.
static u32 for_each_lock(const Shortcut *s, bool grab) {
    enum { ASYNC = 1 };
    X11 *x = &desktop.x;
    u8 num = desktop.keymap.num_lock, state = server_state(s->mods);
    const u8 locks[] = {0, STATE_LOCK, num, STATE_LOCK | num};
    u32 first = 0;
    for (size_t i = 0; i < (num ? COUNT(locks) : 2); i++) {
        u32 request = grab ? x11_call(x, X_GRAB_KEY, 0, x->root,
                                      x11_pair(state | locks[i], s->keycode | ASYNC << 8), ASYNC)
                           : x11_call(x, X_UNGRAB_KEY, s->keycode, x->root, state | locks[i]);
        if (!first) first = request;
    }
    return first;
}

static bool grab(Shortcut *s, Err *err) {
    s->keycode = keymap_find(&desktop.keymap, s->key);
    if (!s->keycode) return fail_shortcut(err, s->mods, s->key, "is not on this keyboard");
    if (x11_succeeded(&desktop.x, for_each_lock(s, true))) return true;
    for_each_lock(s, false);
    s->keycode = 0;
    return fail_shortcut(err, s->mods, s->key, "is already used by another program");
}

bool x_shortcut_register(int id, u8 mods, int key, Err *err) {
    x_shortcut_unregister(id);
    if (shortcut_count == COUNT(shortcuts)) return fail(err, "Too many shortcuts");
    Shortcut s = {.id = id, .mods = mods, .key = key};
    if (!grab(&s, err)) return false;
    shortcuts[shortcut_count++] = s;
    return true;
}

void x_shortcut_unregister(int id) {
    for (size_t i = 0; i < shortcut_count; i++) {
        if (shortcuts[i].id != id) continue;
        if (shortcuts[i].keycode) for_each_lock(&shortcuts[i], false);
        x11_flush(&desktop.x);
        shortcuts[i--] = shortcuts[--shortcut_count];
    }
}

void x_shortcuts_grab_again(void) {
    for (size_t i = 0; i < shortcut_count; i++)
        if (shortcuts[i].keycode) for_each_lock(&shortcuts[i], false);
    for (size_t i = 0; i < shortcut_count; i++)
        grab(&shortcuts[i], NULL);
}

bool x_shortcut_event(const u8 *p) {
    enum { MODIFIERS = STATE_SHIFT | STATE_CTRL | STATE_ALT | STATE_SUPER };
    bool pressed = (p[0] & 0x7F) == X_KEY_PRESS;
    u8 keycode = p[1], state = p[28] & MODIFIERS;
    if (get32(p + 12) != desktop.x.root)
        return false; // reported to our own window: ordinary typing
    for (size_t i = 0; i < shortcut_count; i++) {
        Shortcut *s = &shortcuts[i];
        if (s->keycode != keycode) continue;
        if (!pressed) s->down = false;
        if (!pressed || server_state(s->mods) != state) continue;
        push_event((Event){.kind = EV_HOTKEY, .id = s->id, .repeat = s->down});
        x_input_forget_keys(); // our window will not see these keys go up
        s->down = true;
    }
    return true;
}
