// The mouse. Buttons and movements come as X's own events or through the X Input extension, see
// xinput2.c; both end up here.
#include "x11.h"
#include "base/types.h"

// X has no wheel: each step of one is a click of these.
enum { WHEEL_UP = 4, WHEEL_DOWN = 5, WHEEL_LEFT = 6, WHEEL_RIGHT = 7 };

static void wheel_click(int number, X11Press at) {
    DesktopEvent e = {.kind = EV_WHEEL, .wheel = {.x = at.x, .y = at.y, .mods = at.mods}};
    switch (number) {
    case WHEEL_UP: e.wheel.dy = LINES_PER_STEP; break;
    case WHEEL_DOWN: e.wheel.dy = -LINES_PER_STEP; break;
    case WHEEL_LEFT: e.wheel.dx = -LINES_PER_STEP; break;
    case WHEEL_RIGHT: e.wheel.dx = LINES_PER_STEP; break;
    default: return;
    }
    push_event(e);
}

void x11_button(bool pressed, int number, X11Press at, u32 time) {
    static const u8 BUTTONS[] = {[1] = MOUSE_LEFT,
                                 [2] = MOUSE_MIDDLE,
                                 [3] = MOUSE_RIGHT,
                                 [8] = MOUSE_BACK,
                                 [9] = MOUSE_FORWARD};
    if (number >= WHEEL_UP && number <= WHEEL_RIGHT) {
        if (pressed) wheel_click(number, at);
        return;
    }
    if (number < 0 || number >= (int)COUNT(BUTTONS) || !BUTTONS[number]) return;
    at.button = BUTTONS[number];
    DesktopEvent e = {.kind = EV_MOUSE_UP, .mouse = {.x = at.x, .y = at.y, .button = at.button}};
    if (pressed) {
        e.kind = EV_MOUSE_DOWN;
        e.mouse.clicks = count_clicks(at.button, at.x, at.y, time);
        x11.pointer.last_press = at;
    }
    push_event(e);
}

static void left_window(const XCrossingEvent *e) {
    // Into a child of ours, or only because something took hold of the pointer.
    enum { DETAIL_INFERIOR = 2, MODE_NORMAL = 0 };
    if (e->detail == DETAIL_INFERIOR || e->mode != MODE_NORMAL) return;
    push_event((DesktopEvent){.kind = EV_MOUSE_LEAVE});
}

void x11_pointer_event(const XEvent *e) {
    const XInputEvent *input = &e->input;
    X11Press at = {.x = input->event_x,
                   .y = input->event_y,
                   .root_x = input->root_x,
                   .root_y = input->root_y,
                   .mods = state_mods((u8)input->state)};
    switch (x_event_type(e)) {
    case X_BUTTON_PRESS: x11_button(true, input->detail, at, input->time); break;
    case X_BUTTON_RELEASE: x11_button(false, input->detail, at, input->time); break;
    case X_MOTION_NOTIFY:
        push_event((DesktopEvent){.kind = EV_MOUSE_MOVE, .mouse = {.x = at.x, .y = at.y}});
        break;
    case X_ENTER_NOTIFY: x11_xinput2_pointer_entered(); break;
    case X_LEAVE_NOTIFY: left_window(&e->crossing); break;
    default: break;
    }
}
