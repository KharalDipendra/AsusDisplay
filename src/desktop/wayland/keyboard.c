// Keys. The compositor sends the layout as text and the keys by the kernel's numbers; repeating one
// that is held down is up to us.
#include "wayland.h"
#include "base/clock.h"
#include "base/text.h"
#include <sys/mman.h>
#include <unistd.h>

void wayland_keyboard_start(void) {
    Keyboard *k = &wayland.keyboard;
    if (!k->object) k->object = wl_seat_get_keyboard(wayland.globals.seat);
    // Until the compositor says.
    if (!k->repeat.delay_ms) {
        k->repeat.per_second = 25;
        k->repeat.delay_ms = 600;
    }
}

void wayland_keyboard_stop(void) {
    enum { RELEASE_SINCE = 3 };
    Keyboard *k = &wayland.keyboard;
    if (k->object && wayland.globals.seat_version >= RELEASE_SINCE) wl_keyboard_release(k->object);
    k->object = 0;
    k->repeat.keycode = 0;
}

static void keymap(Event *e) {
    enum { FORMAT_XKB_V1 = 1, LARGEST = 16 << 20 };
    u32 format = event_uint(e), size = event_uint(e);
    int fd = event_take_fd();
    if (fd < 0) return;
    char *text = MAP_FAILED;
    if (format == FORMAT_XKB_V1 && size && size <= LARGEST)
        text = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (text == MAP_FAILED) return;
    Arena a = {0};
    wayland_keymap_read(&wayland.keyboard.map, str_dupn(&a, text, size));
    arena_release(&a);
    munmap(text, size);
}

// ---- typing

static u32 symbol_of(u8 keycode) {
    const Keyboard *k = &wayland.keyboard;
    return keymap_symbol(&k->map, keycode, k->state, k->group);
}

static void push_key_event(DesktopEventKind kind, u8 keycode, bool repeat) {
    const Keyboard *k = &wayland.keyboard;
    push_event((DesktopEvent){.kind = kind,
                              .key = {.code = keymap_key(&k->map, keycode, k->state, k->group),
                                      .mods = state_mods(k->state),
                                      .repeat = repeat}});
}

static void press_key(u8 keycode, bool repeat) {
    Keyboard *k = &wayland.keyboard;
    push_key_event(EV_KEY_DOWN, keycode, repeat);
    u32 symbol = symbol_of(keycode);
    if (!symbol || state_mods(k->state) & (MOD_CTRL | MOD_ALT | MOD_SUPER)) return;
    DesktopEvent text = {.kind = EV_TEXT};
    compose_feed(&k->compose, symbol, text.text);
    if (text.text[0]) push_event(text);
}

static void key(Event *e) {
    enum { FROM_KERNEL_TO_KEYCODE = 8, LAST_KEYCODE = 255 };
    Keyboard *k = &wayland.keyboard;
    wayland.input_serial = event_uint(e);
    event_uint(e); // the time
    u32 code = event_uint(e) + FROM_KERNEL_TO_KEYCODE;
    bool pressed = event_uint(e);
    if (code > LAST_KEYCODE) return;
    u8 keycode = (u8)code;
    if (!pressed) {
        if (k->repeat.keycode == keycode) k->repeat.keycode = 0;
        push_key_event(EV_KEY_UP, keycode, false);
        return;
    }
    press_key(keycode, false);
    // Shift doesn't end the repeating of the key that is held with it.
    if (symbol_is_modifier(symbol_of(keycode))) return;
    k->repeat.keycode = keycode;
    k->repeat.due = now_ms() + (u64)k->repeat.delay_ms;
}

static void modifiers(Event *e) {
    enum { GROUPS = 4 };
    event_uint(e); // the serial
    u32 depressed = event_uint(e), latched = event_uint(e), locked = event_uint(e);
    wayland.keyboard.state = (u8)(depressed | latched | locked);
    wayland.keyboard.group = (int)(event_uint(e) % GROUPS);
}

// ---- repeating

static void repeat_info(Event *e) {
    enum { FASTEST = 1000, LONGEST_DELAY_MS = 60000 };
    int rate = event_int(e), delay = event_int(e);
    wayland.keyboard.repeat.per_second = CLAMP(rate, 0, FASTEST);
    wayland.keyboard.repeat.delay_ms = CLAMP(delay, 1, LONGEST_DELAY_MS);
}

int wayland_next_repeat(void) {
    const Keyboard *k = &wayland.keyboard;
    if (!k->repeat.keycode || k->repeat.per_second <= 0) return -1;
    return (int)MAX((i64)k->repeat.due - (i64)now_ms(), 0);
}

void wayland_repeat_key(void) {
    Keyboard *k = &wayland.keyboard;
    if (wayland_next_repeat() != 0) return;
    // Counted from now, so that a program that was busy doesn't get all the missed ones at once.
    k->repeat.due = now_ms() + (u64)MAX(1000 / k->repeat.per_second, 1);
    press_key(k->repeat.keycode, true);
}

// ---- focus

void wayland_keyboard_focus(bool in) {
    wayland.keyboard.repeat.keycode = 0;
    wayland.keyboard.compose = (Compose){0};
    if (desktop.window.focused == in) return;
    desktop.window.focused = in;
    push_event((DesktopEvent){.kind = in ? EV_FOCUS : EV_BLUR});
}

void wayland_keyboard_event(Event *e) {
    if (e->object != wayland.keyboard.object) {
        // One that we have given back; its descriptor comes all the same.
        if (e->opcode == WL_KEYBOARD_KEYMAP) close(event_take_fd());
        return;
    }
    switch (e->opcode) {
    case WL_KEYBOARD_KEYMAP: keymap(e); break;
    case WL_KEYBOARD_ENTER:
        wayland.input_serial = event_uint(e);
        wayland_keyboard_focus(true);
        break;
    case WL_KEYBOARD_LEAVE: wayland_keyboard_focus(false); break;
    case WL_KEYBOARD_KEY: key(e); break;
    case WL_KEYBOARD_MODIFIERS: modifiers(e); break;
    case WL_KEYBOARD_REPEAT_INFO: repeat_info(e); break;
    default: break;
    }
}
