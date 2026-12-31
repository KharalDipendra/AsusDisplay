// Keys. The X Keyboard extension gives us the layout and tells when it changes; the server itself
// repeats a key that is held down.
#include "x11.h"
#include "base/error.h"

// Stands for whatever keyboard the person types on.
enum { XKB_USE_CORE_KBD = 0x100 };

bool x11_keyboard_start(Err *err) {
    enum { XKB_USE_EXTENSION = 0, XKB_SELECT_EVENTS = 1, XKB_PER_CLIENT_FLAGS = 21 };
    enum { VERSION_MAJOR = 1, VERSION_MINOR = 0 };
    u8 xkb = x11.extensions.xkb.major;
    const struct {
        X_REPLY_HEADER;
    } *reply = NULL;
    if (xkb) {
        u32 request = x_call(xkb, XKB_USE_EXTENSION, x_pair(VERSION_MAJOR, VERSION_MINOR));
        reply = x_reply(request, sizeof *reply, NULL);
    }
    // The reply's detail says whether the version suits the server.
    if (!reply || !reply->detail) return fail(err, "The X server has no XKEYBOARD extension");

    // A held key then sends only presses until it is let go.
    enum { DETECTABLE_AUTO_REPEAT = 1 << 0 };
    x_call(xkb, XKB_PER_CLIENT_FLAGS, XKB_USE_CORE_KBD, DETECTABLE_AUTO_REPEAT,
           DETECTABLE_AUTO_REPEAT, 0, 0, 0);

    enum { NEW_KEYBOARD_NOTIFY = 1 << 0, MAP_NOTIFY = 1 << 1, ANY_PART = 0xFF };
    enum { CLEAR = 0, WANTED = NEW_KEYBOARD_NOTIFY | MAP_NOTIFY };
    x_call(xkb, XKB_SELECT_EVENTS, x_pair(XKB_USE_CORE_KBD, WANTED), x_pair(CLEAR, WANTED),
           x_pair(ANY_PART, ANY_PART));
    return true;
}

void x11_keyboard_load_map(void) {
    enum { XKB_GET_MAP = 8 };
    enum { KEY_TYPES = 1 << 0, KEY_SYMS = 1 << 1, MODIFIER_MAP = 1 << 2 };
    // All of these parts; the zeros are for asking for ranges of others.
    u32 request = x_call(x11.extensions.xkb.major, XKB_GET_MAP,
                         x_pair(XKB_USE_CORE_KBD, KEY_TYPES | KEY_SYMS | MODIFIER_MAP), 0, 0, 0, 0,
                         0);
    size_t len;
    const u8 *reply = x_reply(request, X_PACKET, &len);
    if (reply) x11_keymap_read(&x11.keyboard.map, reply, len);
}

static void type_symbol(u32 symbol) {
    DesktopEvent e = {.kind = EV_TEXT};
    compose_feed(&x11.keyboard.compose, symbol, e.text);
    if (e.text[0]) push_event(e);
}

void x11_keyboard_forget(void) {
    x11.keyboard.compose = (Compose){0};
    x11.keyboard.held = 0;
}

void x11_keyboard_stop(void) {
    arena_release(&x11.keyboard.map.arena);
    x11.keyboard = (X11Keyboard){0};
}

// Follows which key is down. True when this press is only the server repeating it.
static bool is_repeat(bool pressed, u8 keycode) {
    u8 *held = &x11.keyboard.held;
    if (!pressed) {
        if (*held == keycode) *held = 0;
        return false;
    }
    bool again = *held == keycode;
    *held = keycode;
    return again;
}

void x11_key_event(const XInputEvent *e) {
    const Keymap *map = &x11.keyboard.map;
    u8 keycode = e->detail, state = (u8)e->state;
    bool pressed = x_event_type((const XEvent *)e) == X_KEY_PRESS;
    bool repeat = is_repeat(pressed, keycode);
    if (!pressed) return;
    // Which of the person's layouts is in use.
    int group = e->state >> 13 & 3;
    u8 mods = state_mods(state);
    push_event((DesktopEvent){
        .kind = EV_KEY_DOWN,
        .key = {.code = keymap_key(map, keycode, state, group), .mods = mods, .repeat = repeat}});
    if (mods & (MOD_CTRL | MOD_ALT | MOD_SUPER)) return;
    u32 symbol = keymap_symbol(map, keycode, state, group);
    if (symbol) type_symbol(symbol);
}
