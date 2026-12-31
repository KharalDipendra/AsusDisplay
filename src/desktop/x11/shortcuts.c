// System-wide shortcuts: keys grabbed on the root window, so they reach us whichever window has the
// keyboard.
#include "x11.h"
#include "base/error.h"

static u8 server_state(u8 mods) {
    u8 state = 0;
    if (mods & MOD_CTRL) state |= STATE_CTRL;
    if (mods & MOD_ALT) state |= STATE_ALT;
    if (mods & MOD_SHIFT) state |= STATE_SHIFT;
    if (mods & MOD_SUPER) state |= STATE_SUPER;
    return state;
}

// A grab only fires for exactly these modifiers, so each combination of the lock keys needs its
// own. Returns how many there are.
static size_t states_with_locks(u8 mods, u8 states[4]) {
    u8 state = server_state(mods), num_lock = x11.keyboard.map.num_lock;
    states[0] = state;
    states[1] = state | STATE_LOCK;
    states[2] = state | num_lock;
    states[3] = state | STATE_LOCK | num_lock;
    return num_lock ? 4 : 2;
}

static void ungrab(const X11Shortcut *s) {
    u8 states[4];
    if (!s->keycode) return;
    for (size_t i = 0, count = states_with_locks(s->mods, states); i < count; i++)
        x_ungrab_key(x11.screen.root, states[i], s->keycode);
}

static bool grab(X11Shortcut *s, Err *err) {
    s->keycode = keymap_find(&x11.keyboard.map, s->key);
    if (!s->keycode) return fail_shortcut(err, s->mods, s->key, "is not on this keyboard");
    u8 states[4];
    u32 first = 0;
    for (size_t i = 0, count = states_with_locks(s->mods, states); i < count; i++) {
        u32 request = x_grab_key(x11.screen.root, states[i], s->keycode);
        if (i == 0) first = request;
    }
    if (x_succeeded(first)) return true;
    ungrab(s);
    s->keycode = 0;
    return fail_shortcut(err, s->mods, s->key, "is already used by another program");
}

bool x11_shortcut_register(int id, u8 mods, int key, bool once, Err *err) {
    x11_shortcut_unregister(id);
    if (x11.shortcuts.count == COUNT(x11.shortcuts.at)) return fail(err, "Too many shortcuts");
    X11Shortcut s = {.id = id, .mods = mods, .key = key, .once = once};
    if (!grab(&s, err)) return false;
    x11.shortcuts.at[x11.shortcuts.count++] = s;
    return true;
}

void x11_shortcut_unregister(int id) {
    for (size_t i = 0; i < x11.shortcuts.count; i++) {
        X11Shortcut *s = &x11.shortcuts.at[i];
        if (s->id != id) continue;
        ungrab(s);
        x_flush();
        *s = x11.shortcuts.at[--x11.shortcuts.count];
        return;
    }
}

bool x11_has_shortcuts(void) {
    return x11.shortcuts.count;
}

// All are let go first, because a key may have moved to where another one was.
void x11_shortcuts_grab_again(void) {
    for (size_t i = 0; i < x11.shortcuts.count; i++)
        ungrab(&x11.shortcuts.at[i]);
    for (size_t i = 0; i < x11.shortcuts.count; i++)
        grab(&x11.shortcuts.at[i], NULL);
}

// The server repeats a key that is held down as if it were pressed again. True for such a press.
static bool is_repeat(bool pressed, u8 keycode) {
    u8 before = x11.shortcuts.held;
    // Letting go of any key counts. Of two keys the second may be let go when the grab is over, and
    // nobody would tell us.
    x11.shortcuts.held = pressed ? keycode : 0;
    return pressed && keycode == before;
}

bool x11_shortcut_event(const XInputEvent *e) {
    enum { MODIFIERS = STATE_SHIFT | STATE_CTRL | STATE_ALT | STATE_SUPER };
    // Reported to our own window: ordinary typing.
    if (e->event != x11.screen.root) return false;
    bool pressed = x_event_type((const XEvent *)e) == X_KEY_PRESS;
    bool repeats = is_repeat(pressed, e->detail);
    if (!pressed) return true;
    x11_keyboard_forget();
    for (size_t i = 0; i < x11.shortcuts.count; i++) {
        const X11Shortcut *s = &x11.shortcuts.at[i];
        if (s->keycode != e->detail || server_state(s->mods) != (e->state & MODIFIERS)) continue;
        if (repeats && s->once) continue;
        push_event((DesktopEvent){.kind = EV_SHORTCUT, .shortcut = s->id});
    }
    return true;
}
