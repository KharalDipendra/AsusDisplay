// The mouse. What belongs together, such as both directions of a scroll, comes as several events
// that end with a frame.
#include "wayland.h"
#include "base/types.h"
#include <math.h>

// Of the seat, which its pointer has too.
enum { RELEASE_SINCE = 3, FRAME_SINCE = 5 };

void wayland_pointer_start(void) {
    if (!wayland.pointer.object) wayland.pointer.object = wl_seat_get_pointer(wayland.globals.seat);
}

void wayland_pointer_stop(void) {
    u32 *pointer = &wayland.pointer.object, *shape_device = &wayland.cursor.shape_device;
    if (*shape_device) wp_cursor_shape_device_destroy(*shape_device);
    forget_object(*shape_device);
    if (*pointer && wayland.globals.seat_version >= RELEASE_SINCE) wl_pointer_release(*pointer);
    forget_object(*pointer);
    *shape_device = *pointer = 0;
    wayland.pointer.inside = false;
}

// ---- where it is

static void moved_to(Event *e) {
    Pointer *p = &wayland.pointer;
    p->x = (int)floor(event_fixed(e) * (double)desktop.window.scale);
    p->y = (int)floor(event_fixed(e) * (double)desktop.window.scale);
    push_event((DesktopEvent){.kind = EV_MOUSE_MOVE, .mouse = {.x = p->x, .y = p->y}});
}

static void enter(Event *e) {
    Pointer *p = &wayland.pointer;
    p->enter_serial = event_uint(e);
    p->inside = event_uint(e) == wayland.window.surface;
    // Whatever the last window left.
    wayland.cursor.shown = CURSOR_COUNT;
    if (!p->inside) return;
    moved_to(e);
    wayland_show_cursor();
}

static void leave(void) {
    wayland.pointer.inside = false;
    push_event((DesktopEvent){.kind = EV_MOUSE_LEAVE});
}

static void motion(Event *e) {
    event_uint(e); // the time
    moved_to(e);
}

// ---- buttons

static void button(Event *e) {
    // The kernel's numbers for BTN_LEFT, _RIGHT, _MIDDLE, _SIDE, _EXTRA, _FORWARD and _BACK.
    enum { BTN_MOUSE = 0x110 };
    static const u8 BUTTONS[] = {MOUSE_LEFT,    MOUSE_RIGHT,   MOUSE_MIDDLE, MOUSE_BACK,
                                 MOUSE_FORWARD, MOUSE_FORWARD, MOUSE_BACK};
    Pointer *p = &wayland.pointer;
    u32 serial = event_uint(e), time = event_uint(e), code = event_uint(e) - BTN_MOUSE;
    bool pressed = event_uint(e);
    if (code >= COUNT(BUTTONS)) return;
    DesktopEvent out = {.kind = EV_MOUSE_UP,
                        .mouse = {.x = p->x, .y = p->y, .button = BUTTONS[code]}};
    if (pressed) {
        p->press_serial = wayland.input_serial = serial;
        p->pressed_button = out.mouse.button;
        out.kind = EV_MOUSE_DOWN;
        out.mouse.clicks = count_clicks(out.mouse.button, p->x, p->y, time);
    }
    push_event(out);
}

// ---- scrolling

enum { VERTICAL = 0, HORIZONTAL = 1 };

// A wheel says how many steps it turned, a touchpad only how far.
static float lines(int axis) {
    enum { UNITS_PER_LINE = 5 };
    const Pointer *p = &wayland.pointer;
    if (p->scroll.steps[axis] != 0) return (float)(p->scroll.steps[axis] * LINES_PER_STEP);
    return (float)(p->scroll.distance[axis] / UNITS_PER_LINE);
}

static void frame(void) {
    Pointer *p = &wayland.pointer;
    if (p->scroll.any)
        push_event((DesktopEvent){.kind = EV_WHEEL,
                                  .wheel = {.x = p->x,
                                            .y = p->y,
                                            .dx = lines(HORIZONTAL),
                                            .dy = -lines(VERTICAL),
                                            .mods = state_mods(wayland.keyboard.state)}});
    p->scroll = (typeof(p->scroll)){0};
}

static void scrolled(Event *e) {
    enum { STEP_IN_120THS = 120 };
    Pointer *p = &wayland.pointer;
    if (e->opcode == WL_POINTER_AXIS) event_uint(e); // the time
    u32 axis = event_uint(e) & 1;
    if (e->opcode == WL_POINTER_AXIS) p->scroll.distance[axis] += event_fixed(e);
    if (e->opcode == WL_POINTER_AXIS_DISCRETE) p->scroll.steps[axis] += event_int(e);
    if (e->opcode == WL_POINTER_AXIS_VALUE120)
        p->scroll.steps[axis] += event_int(e) / (double)STEP_IN_120THS;
    p->scroll.any = true;
    if (wayland.globals.seat_version < FRAME_SINCE) frame();
}

void wayland_pointer_event(Event *e) {
    if (e->object != wayland.pointer.object) return;
    if (e->opcode == WL_POINTER_ENTER) {
        enter(e);
        return;
    }
    if (!wayland.pointer.inside) return;
    switch (e->opcode) {
    case WL_POINTER_LEAVE: leave(); break;
    case WL_POINTER_MOTION: motion(e); break;
    case WL_POINTER_BUTTON: button(e); break;
    case WL_POINTER_AXIS:
    case WL_POINTER_AXIS_DISCRETE:
    case WL_POINTER_AXIS_VALUE120: scrolled(e); break;
    case WL_POINTER_FRAME: frame(); break;
    default: break;
    }
}
