// The mouse: where it is, its buttons, its wheel, what its pointer looks like, and handing a drag
// to the system.
#include "windows_desktop.h"
#include "base/types.h"

static POINT in_window(HWND hwnd, LPARAM on_screen) {
    POINT at = {GET_X_LPARAM(on_screen), GET_Y_LPARAM(on_screen)};
    ScreenToClient(hwnd, &at);
    return at;
}

static void push_mouse(const Mouse *mouse, DesktopEventKind kind, int button, int clicks) {
    push_event((DesktopEvent){.kind = kind, .mouse = {mouse->x, mouse->y, button, clicks}});
}

// ---- moving

// `part` says where to watch for the mouse leaving: 0 for the window, TME_NONCLIENT for its frame.
static void moved(Window *w, POINT at, DWORD part) {
    Mouse *mouse = &w->mouse;
    if (mouse->inside && at.x == mouse->x && at.y == mouse->y) return; // the system repeats itself
    if (!mouse->inside)
        TrackMouseEvent(&(TRACKMOUSEEVENT){
            .cbSize = sizeof(TRACKMOUSEEVENT), .dwFlags = TME_LEAVE | part, .hwndTrack = w->hwnd});
    mouse->inside = true;
    mouse->x = at.x;
    mouse->y = at.y;
    push_mouse(mouse, EV_MOUSE_MOVE, 0, 0);
}

static void left(Window *w) {
    w->mouse.inside = false;
    push_mouse(&w->mouse, EV_MOUSE_LEAVE, 0, 0);
}

// ---- buttons

static void button_down(Window *w, POINT at, int button, int clicks) {
    Mouse *mouse = &w->mouse;
    SetCapture(w->hwnd); // so that we also hear of it when it goes up elsewhere
    mouse->press_x = mouse->x = at.x;
    mouse->press_y = mouse->y = at.y;
    push_mouse(mouse, EV_MOUSE_DOWN, button, clicks);
}

static void button_up(Window *w, POINT at, int button, WPARAM still_down) {
    enum { ANY_BUTTON = MK_LBUTTON | MK_MBUTTON | MK_RBUTTON | MK_XBUTTON1 | MK_XBUTTON2 };
    w->mouse.x = at.x;
    w->mouse.y = at.y;
    if (!(still_down & ANY_BUTTON)) ReleaseCapture();
    push_mouse(&w->mouse, EV_MOUSE_UP, button, 0);
}

// The message says which of the two.
enum { SIDE_BUTTON = 0 };
static const struct {
    UINT message;
    int button;
    // 0: it goes up.
    int clicks;
} BUTTON_MESSAGES[] = {
    {WM_LBUTTONDOWN, MOUSE_LEFT, 1},     {WM_LBUTTONDBLCLK, MOUSE_LEFT, 2},
    {WM_LBUTTONUP, MOUSE_LEFT, 0},       {WM_MBUTTONDOWN, MOUSE_MIDDLE, 1},
    {WM_MBUTTONDBLCLK, MOUSE_MIDDLE, 2}, {WM_MBUTTONUP, MOUSE_MIDDLE, 0},
    {WM_RBUTTONDOWN, MOUSE_RIGHT, 1},    {WM_RBUTTONDBLCLK, MOUSE_RIGHT, 2},
    {WM_RBUTTONUP, MOUSE_RIGHT, 0},      {WM_XBUTTONDOWN, SIDE_BUTTON, 1},
    {WM_XBUTTONDBLCLK, SIDE_BUTTON, 2},  {WM_XBUTTONUP, SIDE_BUTTON, 0},
};

static bool button_message(Window *w, const MSG *m, LRESULT *answer) {
    size_t i = 0;
    while (i < COUNT(BUTTON_MESSAGES) && BUTTON_MESSAGES[i].message != m->message)
        i++;
    if (i == COUNT(BUTTON_MESSAGES)) return false;
    int button = BUTTON_MESSAGES[i].button, clicks = BUTTON_MESSAGES[i].clicks;
    if (button == SIDE_BUTTON) {
        button = GET_XBUTTON_WPARAM(m->wParam) == XBUTTON1 ? MOUSE_BACK : MOUSE_FORWARD;
        *answer = TRUE; // Windows asks for this with the side buttons only
    }
    POINT at = {GET_X_LPARAM(m->lParam), GET_Y_LPARAM(m->lParam)};
    if (clicks)
        button_down(w, at, button, clicks);
    else
        button_up(w, at, button, m->wParam);
    return true;
}

// The app's own maximise button counts as part of the frame, see window_frame.c. For the app the
// mouse is over the window there like anywhere else.
static bool maximize_button_message(Window *w, const MSG *m) {
    if (m->wParam != HTMAXBUTTON) return false;
    POINT at = in_window(w->hwnd, m->lParam);
    moved(w, at, TME_NONCLIENT);
    if (m->message == WM_NCLBUTTONDOWN || m->message == WM_NCLBUTTONDBLCLK)
        button_down(w, at, MOUSE_LEFT, 1);
    if (m->message == WM_NCLBUTTONUP) button_up(w, at, MOUSE_LEFT, 0);
    return true;
}

// ---- the wheel

static float lines_turned(const MSG *m) {
    enum { USUAL_LINES = 3, LINES_FOR_A_SCREEN = 10 };
    UINT lines = USUAL_LINES;
    bool up_or_down = m->message == WM_MOUSEWHEEL;
    SystemParametersInfoW(up_or_down ? SPI_GETWHEELSCROLLLINES : SPI_GETWHEELSCROLLCHARS, 0, &lines,
                          0);
    if (lines == WHEEL_PAGESCROLL) lines = LINES_FOR_A_SCREEN; // "one screen at a time"
    return (float)GET_WHEEL_DELTA_WPARAM(m->wParam) / WHEEL_DELTA * (float)lines;
}

// The message knows Shift and Ctrl also when the keyboard belongs to another window.
static u8 wheel_mods(const MSG *m) {
    WORD held = GET_KEYSTATE_WPARAM(m->wParam);
    u8 mods = mods_now() & ~(MOD_SHIFT | MOD_CTRL);
    if (held & MK_SHIFT) mods |= MOD_SHIFT;
    if (held & MK_CONTROL) mods |= MOD_CTRL;
    return mods;
}

static void wheel_turned(const MSG *m) {
    float lines = lines_turned(m);
    if (lines == 0) return;
    DesktopEvent e = {.kind = EV_WHEEL, .wheel = {.mods = wheel_mods(m)}};
    if (m->message == WM_MOUSEWHEEL)
        e.wheel.dy = lines;
    else
        e.wheel.dx = lines;
    push_event(e);
}

// ---- the pointer

static void show_cursor(Window *w) {
    static const LPCWSTR NAMES[CURSOR_COUNT] = {
        [CURSOR_ARROW] = IDC_ARROW,          [CURSOR_HAND] = IDC_HAND,
        [CURSOR_TEXT] = IDC_IBEAM,           [CURSOR_RESIZE_H] = IDC_SIZEWE,
        [CURSOR_RESIZE_V] = IDC_SIZENS,      [CURSOR_RESIZE_NWSE] = IDC_SIZENWSE,
        [CURSOR_RESIZE_NESW] = IDC_SIZENESW,
    };
    SetCursor(LoadCursorW(NULL, NAMES[atomic_load(&w->cursor)])); // the system keeps these loaded
}

// Whether the pointer is the app's to change: over the frame and other windows it is not.
static bool pointer_is_ours(HWND hwnd) {
    if (GetCapture() == hwnd) return true;
    POINT at;
    return GetCursorPos(&at) && WindowFromPoint(at) == hwnd
           && SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(at.x, at.y)) == HTCLIENT;
}

// Windows asks again whenever the mouse moves.
static bool cursor_asked_for(Window *w, const MSG *m, LRESULT *answer) {
    WORD part = LOWORD(m->lParam);
    if (part != HTCLIENT && part != HTMAXBUTTON) return false;
    show_cursor(w);
    *answer = TRUE;
    return true;
}

void window_set_cursor(Cursor c) {
    if (atomic_exchange(&desktop.window.cursor, (int)c) != (int)c)
        PostMessageW(desktop.window.hwnd, WM_CHANGE_CURSOR, 0, 0);
}

// ---- drags

void window_start_move(void) {
    PostMessageW(desktop.window.hwnd, WM_BEGIN_DRAG, HTCAPTION, 0);
}

void window_start_resize(Edge edge) {
    static const WPARAM PARTS[] = {
        [EDGE_TOP] = HTTOP,
        [EDGE_BOTTOM] = HTBOTTOM,
        [EDGE_LEFT] = HTLEFT,
        [EDGE_RIGHT] = HTRIGHT,
        [EDGE_TOP_LEFT] = HTTOPLEFT,
        [EDGE_TOP_RIGHT] = HTTOPRIGHT,
        [EDGE_BOTTOM_LEFT] = HTBOTTOMLEFT,
        [EDGE_BOTTOM_RIGHT] = HTBOTTOMRIGHT,
    };
    if (edge != EDGE_NONE) PostMessageW(desktop.window.hwnd, WM_BEGIN_DRAG, PARTS[edge], 0);
}

// Makes Windows believe that the press was on this part of its own frame. It doesn't come back
// before the drag is over, and never tells us that the button went up.
static void begin_drag(Window *w, WPARAM part) {
    if (GetKeyState(VK_LBUTTON) >= 0) return; // let go in the meantime
    ReleaseCapture();
    push_event((DesktopEvent){.kind = EV_MOUSE_UP,
                              .mouse = {w->mouse.press_x, w->mouse.press_y, MOUSE_LEFT, 0}});
    POINT at;
    GetCursorPos(&at);
    SendMessageW(w->hwnd, WM_NCLBUTTONDOWN, part, MAKELPARAM(at.x, at.y));
}

// ----------------------------------------------------------------

bool mouse_message(Window *w, const MSG *m, LRESULT *answer) {
    switch (m->message) {
    case WM_MOUSEMOVE:
        moved(w, (POINT){GET_X_LPARAM(m->lParam), GET_Y_LPARAM(m->lParam)}, 0);
        return true;
    case WM_NCMOUSEMOVE:
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONUP:
    case WM_NCLBUTTONDBLCLK: return maximize_button_message(w, m);
    case WM_MOUSELEAVE:
    case WM_NCMOUSELEAVE: left(w); return true;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: wheel_turned(m); return true;
    case WM_SETCURSOR: return cursor_asked_for(w, m, answer);
    case WM_CHANGE_CURSOR:
        if (pointer_is_ours(w->hwnd)) show_cursor(w);
        return true;
    case WM_BEGIN_DRAG: begin_drag(w, m->wParam); return true;
    default: return button_message(w, m, answer);
    }
}
