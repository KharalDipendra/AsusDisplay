// The window's frame. The system's own reaches a little further than what one sees, except at the
// top, where the app's picture covers the title bar. There we say ourselves where the edge to pull
// at is, and where the app draws its maximise button.
#include "windows_desktop.h"
#include "base/thread.h"
#include <dwmapi.h>
#include <shellapi.h>

// ---- sizes

// How far the invisible border reaches out of what one sees, where the mouse resizes the window.
static int border_size(UINT dpi) {
    return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi)
           + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

SIZE frame_outer_size(int width, int height, int dpi) {
    RECT r = {0, 0, width, height};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, (UINT)dpi);
    // What it adds above 0 is the title bar's height, and that room is ours.
    return (SIZE){r.right - r.left, r.bottom};
}

static void limit_size(const Window *w, MINMAXINFO *limits) {
    SIZE s = frame_outer_size(in_pixels(w->min_width, w->dpi), in_pixels(w->min_height, w->dpi),
                              w->dpi);
    limits->ptMinTrackSize = (POINT){s.cx, s.cy};
}

// ---- from the window's rectangle to that of the app's picture

static bool taskbar_hides_at(UINT edge, RECT monitor) {
    enum { GET_AUTO_HIDE_BAR_OF_MONITOR = 11 };
    APPBARDATA question = {.cbSize = sizeof question, .uEdge = edge, .rc = monitor};
    return SHAppBarMessage(GET_AUTO_HIDE_BAR_OF_MONITOR, &question) != 0;
}

// A taskbar that hides itself only comes back when the mouse can touch the screen's edge past our
// window.
static void leave_room_for_taskbar(HWND hwnd, RECT *r) {
    enum { ROOM = 2 };
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    APPBARDATA question = {.cbSize = sizeof question};
    if (!(SHAppBarMessage(ABM_GETSTATE, &question) & ABS_AUTOHIDE)) return;
    if (taskbar_hides_at(ABE_LEFT, monitor.rcMonitor)) r->left += ROOM;
    if (taskbar_hides_at(ABE_TOP, monitor.rcMonitor)) r->top += ROOM;
    if (taskbar_hides_at(ABE_RIGHT, monitor.rcMonitor)) r->right -= ROOM;
    if (taskbar_hides_at(ABE_BOTTOM, monitor.rcMonitor)) r->bottom -= ROOM;
}

static LRESULT client_area(const MSG *m) {
    RECT *r = (RECT *)m->lParam; // first in either structure that the message comes with
    LONG top = r->top;
    LRESULT answer = DefWindowProcW(m->hwnd, WM_NCCALCSIZE, m->wParam, m->lParam);
    r->top = top;
    if (!IsZoomed(m->hwnd)) return answer;
    r->top += border_size(GetDpiForWindow(m->hwnd)); // maximised, it sticks out of the monitor
    leave_room_for_taskbar(m->hwnd, r);
    return answer;
}

// ---- which part is where

static LRESULT top_edge(const Window *w, int x) {
    enum { CORNER = 12 }; // points
    int corner = in_pixels(CORNER, w->dpi);
    if (x < corner) return HTTOPLEFT;
    if (x >= w->client_width - corner) return HTTOPRIGHT;
    return HTTOP;
}

// Windows 11 shows its snap layouts over what we call the maximise button.
static bool over_maximize_button(Window *w, POINT at) {
    mutex_lock(&w->lock);
    Rect b = w->maximize_button;
    mutex_unlock(&w->lock);
    return at.x >= b.x && at.x < b.x + b.w && at.y >= b.y && at.y < b.y + b.h;
}

static LRESULT part_at(Window *w, const MSG *m) {
    enum { TOP_EDGE = 6 }; // points
    LRESULT part = DefWindowProcW(m->hwnd, WM_NCHITTEST, m->wParam, m->lParam);
    if (part != HTCLIENT) return part;
    POINT at = {GET_X_LPARAM(m->lParam), GET_Y_LPARAM(m->lParam)};
    ScreenToClient(m->hwnd, &at);
    if (at.y < in_pixels(TOP_EDGE, w->dpi) && !IsZoomed(m->hwnd)) return top_edge(w, at.x);
    return over_maximize_button(w, at) ? HTMAXBUTTON : HTCLIENT;
}

void window_set_maximize_button(Rect r) {
    Window *w = &desktop.window;
    mutex_lock(&w->lock);
    w->maximize_button = r;
    mutex_unlock(&w->lock);
}

// ---- the thin line around the window

void frame_follow_theme(const Window *w) {
    enum { USE_IMMERSIVE_DARK_MODE = 20, SAME_BEFORE_WINDOWS_10_2004 = 19 };
    if (!w->hwnd) return;
    BOOL dark = desktop_prefers_dark();
    if (FAILED(DwmSetWindowAttribute(w->hwnd, USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark)))
        DwmSetWindowAttribute(w->hwnd, SAME_BEFORE_WINDOWS_10_2004, &dark, sizeof dark);
}

// ----------------------------------------------------------------

bool frame_message(Window *w, const MSG *m, LRESULT *answer) {
    enum { DRAW_NO_TITLE_BAR = -1 };
    switch (m->message) {
    case WM_NCCALCSIZE: *answer = client_area(m); return true;
    case WM_NCHITTEST: *answer = part_at(w, m); return true;
    case WM_NCACTIVATE:
        *answer = DefWindowProcW(m->hwnd, m->message, m->wParam, DRAW_NO_TITLE_BAR);
        return true;
    case WM_GETMINMAXINFO: limit_size(w, (MINMAXINFO *)m->lParam); return true;
    default: return false;
    }
}
