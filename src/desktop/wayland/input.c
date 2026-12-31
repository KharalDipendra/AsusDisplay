// Keys, the mouse and its pointer picture under Wayland.
#include "wayland.h"
#include "base/clock.h"
#include "base/text.h"
#include <math.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static WlSerials serials;
WlSerials wl_serials(void) {
    return serials;
}
static u8 key_state;  // STATE_ bits
static int key_group; // which of the user's layouts is on

// ---- the pointer's picture

static struct {
    bool inside; // the pointer is over our window
    u32 serial, shape_device, surface;
    WlMemory memory;
    Cursor shown;
    float shown_scale;
} cursor = {.shown = CURSOR_COUNT};

static void show_shape(Cursor c) { // the compositor draws it
    static const u8 shapes[CURSOR_COUNT] = {
        [CURSOR_ARROW] = 1,        [CURSOR_HAND] = 4,      [CURSOR_TEXT] = 9,
        [CURSOR_RESIZE_H] = 26,    [CURSOR_RESIZE_V] = 27, [CURSOR_RESIZE_NWSE] = 29,
        [CURSOR_RESIZE_NESW] = 28, [CURSOR_MOVE] = 13,     [CURSOR_FORBIDDEN] = 15,
    };
    if (!cursor.shape_device) {
        cursor.shape_device = wl_new(WL_SHAPE_DEVICE);
        wl_call(wl.shapes, SHAPE_MANAGER_GET_POINTER, cursor.shape_device, wl.pointer);
    }
    wl_call(cursor.shape_device, SHAPE_DEVICE_SET_SHAPE, cursor.serial, shapes[c]);
}

// A buffer's sides have to be multiples of the scale, so there may be an empty margin at the right
// and the bottom.
static bool copy_image(const CursorImage *image, int scale) {
    wl_memory_free(&cursor.memory);
    int width = (image->width + scale - 1) / scale * scale,
        height = (image->height + scale - 1) / scale * scale;
    if (!wl_memory_make(&cursor.memory, width, height, true)) return false;
    for (int y = 0; y < image->height; y++)
        memcpy(cursor.memory.pixels + y * width, image->pixels + y * image->width,
               (size_t)image->width * 4);
    return true;
}

static void show_image(Cursor c) {
    float wanted = wl_scale();
    int scale = MAX((int)wanted, 1);
    if ((float)scale < wanted) scale++;
    Arena a = {0};
    CursorImage image;
    bool found = cursor_load(&a, c, desktop.settings.cursor_theme,
                             desktop.settings.cursor_size * scale, &image)
                 && copy_image(&image, scale);
    if (found) {
        if (!cursor.surface)
            wl_call(wl.compositor, COMPOSITOR_CREATE_SURFACE, cursor.surface = wl_new(WL_SURFACE));
        wl_call(wl.pointer, POINTER_SET_CURSOR, cursor.serial, cursor.surface,
                (u32)(image.hot_x / scale), (u32)(image.hot_y / scale));
        wl_call(cursor.surface, SURFACE_SET_BUFFER_SCALE, (u32)scale);
        wl_call(cursor.surface, SURFACE_ATTACH, cursor.memory.id, 0, 0);
        wl_call(cursor.surface, SURFACE_DAMAGE_BUFFER, 0, 0, (u32)cursor.memory.width,
                (u32)cursor.memory.height);
        wl_call(cursor.surface, SURFACE_COMMIT);
    }
    arena_release(&a);
}

void wl_show_cursor(void) {
    Cursor c = the_window.cursor;
    if (!cursor.inside || c >= CURSOR_COUNT
        || (c == cursor.shown && wl_scale() == cursor.shown_scale))
        return;
    cursor.shown = c;
    cursor.shown_scale = wl_scale();
    if (wl.shapes)
        show_shape(c);
    else
        show_image(c);
    wl_flush();
}

// ---- mouse

enum { VERTICAL = 0, HORIZONTAL = 1 };
static struct {
    bool moved;
    double distance[2], steps[2];
} scroll; // collected until the pointer's frame event

static void push_mouse(Event e) {
    e.x = serials.x;
    e.y = serials.y;
    e.mods = state_mods(key_state);
    push_event(e);
}

static void pointer_at(WlEvent *e) {
    serials.x = (int)floor(wl_fixed(e) * (double)the_window.scale);
    serials.y = (int)floor(wl_fixed(e) * (double)the_window.scale);
    push_mouse((Event){.kind = EV_MOUSE_MOVE});
}

static void pointer_enters(WlEvent *e) {
    cursor.serial = wl_u32(e);
    cursor.inside = wl_u32(e) == wl_window_surface();
    cursor.shown = CURSOR_COUNT; // whatever the last window left
    if (!cursor.inside) return;
    pointer_at(e);
    wl_show_cursor();
}

static void button(WlEvent *e) {
    enum { FIRST = 0x110 };
    static const u8 buttons[] = {MOUSE_LEFT,    MOUSE_RIGHT,   MOUSE_MIDDLE, MOUSE_BACK,
                                 MOUSE_FORWARD, MOUSE_FORWARD, MOUSE_BACK};
    u32 serial = wl_u32(e), time = wl_u32(e), code = wl_u32(e) - FIRST;
    bool pressed = wl_u32(e);
    if (code >= COUNT(buttons)) return;
    Event event = {.kind = pressed ? EV_MOUSE_DOWN : EV_MOUSE_UP, .button = buttons[code]};
    if (pressed) {
        serials.button = serials.key_or_button = serial;
        serials.button_pressed = event.button;
        event.clicks = count_clicks(event.button, serials.x, serials.y, time);
    }
    push_mouse(event);
}

// A wheel says how many steps it turned, a touchpad only how far.
static float lines(int axis) {
    enum { UNITS_PER_LINE = 5 };
    double n = scroll.steps[axis] != 0 ? scroll.steps[axis] * LINES_PER_STEP
                                       : scroll.distance[axis] / UNITS_PER_LINE;
    return (float)n;
}
static void finish_scroll(void) {
    if (scroll.moved)
        push_mouse((Event){.kind = EV_WHEEL, .dx = lines(HORIZONTAL), .dy = -lines(VERTICAL)});
    scroll = (typeof(scroll)){0};
}

static void pointer_event(WlEvent *e) {
    enum {
        ENTER,
        LEAVE,
        MOTION,
        BUTTON,
        AXIS,
        FRAME,
        AXIS_SOURCE,
        AXIS_STOP,
        AXIS_STEPS,
        AXIS_PARTS,
        FRAMES_SINCE = 5
    };
    if (e->code == ENTER) return pointer_enters(e);
    if (!cursor.inside) return;
    switch (e->code) {
    case LEAVE:
        cursor.inside = false;
        push_event((Event){.kind = EV_MOUSE_LEAVE});
        return;
    case MOTION:
        wl_u32(e); // the time
        return pointer_at(e);
    case BUTTON: return button(e);
    case AXIS:
    case AXIS_STEPS:
    case AXIS_PARTS: {
        if (e->code == AXIS) wl_u32(e);
        u32 axis = wl_u32(e) & 1;
        if (e->code == AXIS)
            scroll.distance[axis] += wl_fixed(e);
        else
            scroll.steps[axis] += e->code == AXIS_PARTS ? wl_i32(e) / 120.0 : wl_i32(e);
        scroll.moved = true;
        if (wl.seat_version < FRAMES_SINCE) finish_scroll();
        return;
    }
    case FRAME: return finish_scroll();
    default: return;
    }
}

// ---- keyboard

static Keymap keymap;
static Compose compose;
static struct {
    int per_second, delay_ms;
    u8 keycode;
    u64 due;
} repeat;

static void read_keymap(WlEvent *e) {
    enum { TEXT_FORMAT = 1, LARGEST = 16 << 20 };
    u32 format = wl_u32(e), size = wl_u32(e);
    int fd = wl_take_fd();
    if (fd < 0) return;
    char *text = format == TEXT_FORMAT && size && size <= LARGEST
                     ? mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0)
                     : MAP_FAILED;
    close(fd);
    if (text == MAP_FAILED) return;
    Arena a = {0};
    keymap_read_text(&keymap, str_dupn(&a, text, size));
    arena_release(&a);
    munmap(text, size);
}

static void type_key(u8 keycode, bool repeated) {
    u32 symbol = keymap_symbol(&keymap, keycode, key_state, key_group);
    Event e = {.kind = EV_KEY_DOWN,
               .key = keymap_key(&keymap, keycode, key_state, key_group),
               .mods = state_mods(key_state),
               .repeat = repeated};
    push_event(e);
    if (!symbol || e.mods & (MOD_CTRL | MOD_ALT | MOD_SUPER)) return;
    Event text = {.kind = EV_TEXT};
    compose_feed(&compose, symbol, text.text);
    if (text.text[0]) push_event(text);
}

static void key_event(WlEvent *e) {
    enum { FROM_KERNEL_TO_KEYCODE = 8 };
    u32 serial = wl_u32(e);
    wl_u32(e);
    u32 code = wl_u32(e) + FROM_KERNEL_TO_KEYCODE;
    bool pressed = wl_u32(e);
    serials.key_or_button = serial;
    if (code > 255) return;
    u8 keycode = (u8)code;
    if (!pressed) {
        if (repeat.keycode == keycode) repeat.keycode = 0;
        push_event((Event){.kind = EV_KEY_UP,
                           .key = keymap_key(&keymap, keycode, key_state, key_group),
                           .mods = state_mods(key_state)});
        return;
    }
    type_key(keycode, false);
    if (symbol_is_modifier(keymap_symbol(&keymap, keycode, key_state, key_group))) return;
    repeat.keycode = keycode;
    repeat.due = now_ms() + (u64)repeat.delay_ms;
}

int wl_next_repeat(void) {
    if (!repeat.keycode || repeat.per_second <= 0) return -1;
    return (int)MAX((i64)repeat.due - (i64)now_ms(), 0);
}
void wl_repeat_key(void) {
    if (wl_next_repeat() != 0) return;
    // Counted from now, so that a program that was busy does not get all the missed ones at once.
    repeat.due = now_ms() + (u64)MAX(1000 / repeat.per_second, 1);
    type_key(repeat.keycode, true);
}

static void focus(bool in) {
    repeat.keycode = 0;
    compose = (Compose){0};
    if (the_window.focused == in) return;
    the_window.focused = in;
    push_event((Event){.kind = in ? EV_FOCUS : EV_BLUR});
}

// The compositor cannot say that the pointer and the keyboard left a surface that is gone: a held
// key would repeat for ever.
void wl_input_left_window(void) {
    focus(false);
    cursor.inside = false;
}

static void keyboard_event(WlEvent *e) {
    enum { KEYMAP, ENTER, LEAVE, KEY, MODIFIERS, REPEAT };
    switch (e->code) {
    case KEYMAP: return read_keymap(e);
    case ENTER: serials.key_or_button = wl_u32(e); return focus(true);
    case LEAVE: return focus(false);
    case KEY: return key_event(e);
    case MODIFIERS: {
        wl_u32(e); // the serial; then held, latched and locked ones
        u32 state = wl_u32(e);
        state |= wl_u32(e);
        state |= wl_u32(e);
        key_state = (u8)state;
        key_group = (int)(wl_u32(e) & 3);
        return;
    }
    case REPEAT:
        repeat.per_second = wl_i32(e);
        repeat.per_second = CLAMP(repeat.per_second, 0, 1000);
        repeat.delay_ms = wl_i32(e);
        repeat.delay_ms = CLAMP(repeat.delay_ms, 1, 60000);
        return;
    default: return;
    }
}

void wl_input_event(WlEvent *e) {
    if (e->object == wl.pointer)
        pointer_event(e);
    else if (e->object == wl.keyboard)
        keyboard_event(e);
    else if (e->kind == WL_KEYBOARD && e->code == 0)
        close(wl_take_fd()); // a keyboard that we have given back
}

// ---- start and stop

static void drop_pointer(void) {
    enum { RELEASE_SINCE = 3 };
    if (cursor.shape_device) wl_call(cursor.shape_device, SHAPE_DEVICE_DESTROY);
    wl_forget(cursor.shape_device);
    if (wl.pointer && wl.seat_version >= RELEASE_SINCE) wl_call(wl.pointer, POINTER_RELEASE);
    wl_forget(wl.pointer);
    cursor.shape_device = wl.pointer = 0;
    cursor.inside = false;
}
static void drop_keyboard(void) {
    enum { RELEASE_SINCE = 3 };
    if (wl.keyboard && wl.seat_version >= RELEASE_SINCE) wl_call(wl.keyboard, KEYBOARD_RELEASE);
    wl.keyboard = 0;
    repeat.keycode = 0;
}

// Called whenever the seat's devices change: a mouse can come and go.
void wl_input_start(u32 capabilities) {
    enum { HAS_POINTER = 1, HAS_KEYBOARD = 2 };
    if (capabilities & HAS_POINTER && !wl.pointer)
        wl_call(wl.seat, SEAT_GET_POINTER, wl.pointer = wl_new(WL_POINTER));
    if (capabilities & HAS_KEYBOARD && !wl.keyboard)
        wl_call(wl.seat, SEAT_GET_KEYBOARD, wl.keyboard = wl_new(WL_KEYBOARD));
    if (!(capabilities & HAS_POINTER)) drop_pointer();
    if (!(capabilities & HAS_KEYBOARD)) drop_keyboard();
    if (!repeat.delay_ms)
        repeat = (typeof(repeat)){.per_second = 25, .delay_ms = 600}; // until the compositor says
}

void wl_input_stop(void) {
    drop_pointer();
    drop_keyboard();
    wl_memory_free(&cursor.memory);
    cursor = (typeof(cursor)){.shown = CURSOR_COUNT};
    scroll = (typeof(scroll)){0};
    repeat = (typeof(repeat)){0};
    serials = (WlSerials){0};
    compose = (Compose){0};
    key_state = 0;
    key_group = 0;
    arena_release(&keymap.arena);
    keymap = (Keymap){0};
}
