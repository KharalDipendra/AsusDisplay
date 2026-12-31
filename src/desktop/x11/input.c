// Keys and the mouse. Smooth scrolling comes from the X Input extension, which reports how far a
// wheel or touchpad moved; servers without it send a click of button 4 to 7 for each step.
#include "base/types.h"
#include "desktop/desktop_linux.h"
#include <string.h>

static Press last_press;
Press x_last_press(void) {
    return last_press;
}

// ---- keyboard

static bool key_down[256];
static Compose compose;

void x_input_forget_keys(void) {
    memset(key_down, 0, sizeof key_down);
    compose = (Compose){0};
}

static void type_symbol(u32 symbol) {
    Event e = {.kind = EV_TEXT};
    compose_feed(&compose, symbol, e.text);
    if (e.text[0]) push_event(e);
}

static void key_event(const u8 *p) {
    bool pressed = (p[0] & 0x7F) == X_KEY_PRESS;
    u8 keycode = p[1], state = p[28];
    int group = p[29] >> 5 & 3; // which of the user's layouts is on
    Event e = {.kind = pressed ? EV_KEY_DOWN : EV_KEY_UP,
               .key = keymap_key(&desktop.keymap, keycode, state, group),
               .mods = state_mods(state)};
    e.repeat = pressed && key_down[keycode];
    key_down[keycode] = pressed;
    push_event(e);
    u32 symbol = pressed && !(e.mods & (MOD_CTRL | MOD_ALT | MOD_SUPER))
                     ? keymap_symbol(&desktop.keymap, keycode, state, group)
                     : 0;
    if (symbol) type_symbol(symbol);
}

// ---- mouse

static void press(Event e, int root_x, int root_y, u32 time) {
    e.clicks = count_clicks(e.button, e.x, e.y, time);
    last_press = (Press){root_x, root_y, e.x, e.y, e.button};
    push_event(e);
}

static void wheel_click(int x, int y, u8 mods, int button) {
    Event e = {.kind = EV_WHEEL, .x = x, .y = y, .mods = mods};
    if (button == 4) e.dy = LINES_PER_STEP;
    if (button == 5) e.dy = -LINES_PER_STEP;
    if (button == 6) e.dx = -LINES_PER_STEP;
    if (button == 7) e.dx = LINES_PER_STEP;
    push_event(e);
}

static void button(bool pressed, int number, Event e, int root_x, int root_y, u32 time) {
    if (number >= 4 && number <= 7) {
        if (pressed) wheel_click(e.x, e.y, e.mods, number);
        return;
    }
    e.button = number <= 3 ? number : number == 8 ? MOUSE_BACK : number == 9 ? MOUSE_FORWARD : 0;
    if (!e.button) return;
    e.kind = pressed ? EV_MOUSE_DOWN : EV_MOUSE_UP;
    if (pressed)
        press(e, root_x, root_y, time);
    else
        push_event(e);
}

static void mouse_event(const u8 *p) {
    int type = p[0] & 0x7F;
    Event e = {.kind = EV_MOUSE_MOVE,
               .x = (i16)get16(p + 24),
               .y = (i16)get16(p + 26),
               .mods = state_mods(p[28])};
    if (type == X_MOTION)
        push_event(e);
    else
        button(type == X_BUTTON_PRESS, p[1], e, (i16)get16(p + 20), (i16)get16(p + 22),
               get32(p + 4));
}

// ---- smooth scrolling

enum { XI_SELECT_EVENTS = 46, XI_QUERY_VERSION = 47, XI_QUERY_DEVICE = 48 };
enum { XI_DEVICE_CHANGED = 1, XI_BUTTON_PRESS = 4, XI_BUTTON_RELEASE = 5, XI_MOTION = 6 };

// A scroll axis counts up for ever; what matters is how far it went since last time.
typedef struct {
    u16 device, axis;
    bool horizontal;
    double step, last;
} ScrollAxis;
static ScrollAxis axes[32];
static size_t axis_count;
static u16 axes_asked; // number of the request that told where they stand

static double fixed32(const u8 *p) {
    return (i32)get32(p) + get32(p + 4) / 4294967296.0;
}

// A class that a device has: an axis and where it stands, or that an axis scrolls. The server may
// send them in any order.
static void read_class(const u8 *c, size_t size, u16 device, double value[static UINT8_MAX + 1]) {
    enum { AXIS = 2, SCROLL = 3, AXIS_SIZE = 44, SCROLL_SIZE = 24, HORIZONTAL = 2 };
    int kind = get16(c);
    if (kind == AXIS && size >= AXIS_SIZE) value[get16(c + 6) & UINT8_MAX] = fixed32(c + 28);
    if (kind != SCROLL || size < SCROLL_SIZE || axis_count == COUNT(axes)) return;
    double step = fixed32(c + 16);
    bool horizontal = get16(c + 8) == HORIZONTAL;
    if (step != 0)
        axes[axis_count++] = (ScrollAxis){
            .device = device, .axis = get16(c + 6), .horizontal = horizontal, .step = step};
}

static void find_axes(void) {
    enum { ALL_DEVICES = 0, HEADER = 32, DEVICE = 12 };
    X11 *x = &desktop.x;
    size_t len;
    const u8 *r = x11_reply(x, x11_call(x, desktop.xinput.major, XI_QUERY_DEVICE, ALL_DEVICES),
                            &len);
    axis_count = 0;
    axes_asked = (u16)x->sent;
    if (!r) return;
    size_t at = HEADER;
    for (int devices = get16(r + 8); devices && at + DEVICE <= len; devices--) {
        u16 id = get16(r + at), classes = get16(r + at + 6);
        at += DEVICE + ((size_t)get16(r + at + 8) + 3) / 4 * 4;
        double value[UINT8_MAX + 1] = {0};
        size_t first = axis_count;
        for (; classes && at + 4 <= len; classes--) {
            size_t size = (size_t)get16(r + at + 2) * 4;
            if (size < 4 || size > len - at) break;
            read_class(r + at, size, id, value);
            at += size;
        }
        for (size_t i = first; i < axis_count; i++)
            axes[i].last = value[axes[i].axis & UINT8_MAX];
        if (classes) return;
    }
}

static void axis_moved(u16 device, int number, double value, Event *e) {
    for (size_t i = 0; i < axis_count; i++) {
        ScrollAxis *a = &axes[i];
        if (a->device != device || a->axis != number) continue;
        float lines = (float)((value - a->last) / a->step * LINES_PER_STEP);
        a->last = value;
        if (a->horizontal)
            e->dx += lines;
        else
            e->dy -= lines; // the axis counts down the page
    }
}

static bool device_known(u16 device) {
    for (size_t i = 0; i < axis_count; i++)
        if (axes[i].device == device) return true;
    return false;
}

static struct {
    bool known;
    int x, y;
} pointer; // where the app was told that it is

// Each turn of a wheel comes as a movement too, mostly by nothing.
static void pointer_at(Event e) {
    if (pointer.known && pointer.x == e.x && pointer.y == e.y) return;
    pointer = (typeof(pointer)){true, e.x, e.y};
    push_event(e);
}

static void smooth_event(const u8 *p, size_t len) {
    enum { FIXED = 80, EMULATED = 1 << 16, REASON_DEVICE_CHANGED = 2 };
    int type = get16(p + 8);
    if (type == XI_DEVICE_CHANGED) {
        if (p[20] == REASON_DEVICE_CHANGED || !device_known(get16(p + 18))) find_axes();
        return;
    }
    size_t buttons = (size_t)get16(p + 48) * 4, mask = (size_t)get16(p + 50) * 4;
    if (len < FIXED || len - FIXED < buttons + mask) return;
    Event e = {.kind = EV_MOUSE_MOVE,
               .x = (i32)get32(p + 40) >> 16,
               .y = (i32)get32(p + 44) >> 16,
               .mods = state_mods(p[72])};
    desktop.time = get32(p + 12);
    if (type != XI_MOTION) {
        // Turns of a smooth wheel are also sent as clicks for older programs; we have already seen
        // those.
        bool counted = get32(p + 56) & EMULATED;
        if (!counted)
            button(type == XI_BUTTON_PRESS, (int)get32(p + 16), e, (i32)get32(p + 32) >> 16,
                   (i32)get32(p + 36) >> 16, get32(p + 12));
        return;
    }
    pointer_at(e);
    if ((i16)(get16(p + 2) - axes_asked) < 0)
        return; // from before we asked: the answer had it in already
    e.kind = EV_WHEEL;
    const u8 *bits = p + FIXED + buttons, *value = bits + mask, *end = p + len;
    for (int i = 0; i < (int)mask * 8; i++) {
        if (!(bits[i / 8] >> (i % 8) & 1)) continue;
        if (end - value < 8) break;
        axis_moved(get16(p + 52), i, fixed32(value), &e);
        value += 8;
    }
    if (e.dx != 0 || e.dy != 0) push_event(e);
}

void x_input_start(u32 window) {
    enum {
        ALL_MASTER_DEVICES = 1,
        EVENTS = 1 << XI_DEVICE_CHANGED | 1 << XI_BUTTON_PRESS | 1 << XI_BUTTON_RELEASE
                 | 1 << XI_MOTION
    };
    X11 *x = &desktop.x;
    x_input_forget_keys();
    pointer.known = false;
    u8 major = desktop.xinput.major;
    const u8 *r = major ? x11_reply(x, x11_call(x, major, XI_QUERY_VERSION, x11_pair(2, 1)), NULL)
                        : NULL;
    if (!r || get16(r + 8) != 2) return; // the plain events are selected anyway
    find_axes();
    x11_call(x, major, XI_SELECT_EVENTS, window, 1, x11_pair(ALL_MASTER_DEVICES, 1), EVENTS);
}

// ----------------------------------------------------------------

bool x_input_event(const u8 *p, size_t len) {
    switch (p[0] & 0x7F) {
    case X_KEY_PRESS:
    case X_KEY_RELEASE: key_event(p); return true;
    case X_BUTTON_PRESS:
    case X_BUTTON_RELEASE:
    case X_MOTION: mouse_event(p); return true;
    case X_ENTER: // it may have scrolled elsewhere in the meantime
        if (axis_count) find_axes();
        pointer.known = false;
        return true;
    case X_LEAVE:
        if (p[1] != 2 && p[30] == 0)
            push_event((Event){.kind = EV_MOUSE_LEAVE}); // not into a child, nor because of a grab
        return true;
    case X_GENERIC_EVENT:
        if (p[1] == desktop.xinput.major && len >= 60) smooth_event(p, len);
        return true;
    default: return false;
    }
}
