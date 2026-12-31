// The window: its frame, size, state and picture.
//
// It has every style of an ordinary window, so that Windows keeps giving it its shadow, rounded
// corners, snapping and animations, but the app's picture reaches up over the title bar. The
// invisible borders at the other three sides stay the system's.
#include "windows_desktop.h"
#include "base/error.h"
#include "base/thread.h"
#include "base/utf16.h"
#include <dwmapi.h>
#include <shellapi.h>
#include <string.h>

enum { WM_BEGIN_DRAG = WM_APP + 1, WM_CHANGE_CURSOR }; // from the main thread

struct Window the_window;
typedef struct {
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ old_bitmap;
    u32 *pixels;
    int width, height; // what the bitmap has room for, at least the window's size
    bool drawn;        // it holds something to show
} Picture;

static Mutex picture_lock = MUTEX_INIT; // both threads copy the picture to the screen
static Picture picture;
static Mutex state_lock = MUTEX_INIT;
static WindowState state;
static HANDLE size_drawn;         // set when the app has shown a picture of the latest size
static volatile LONG wanted_size; // that size, as MAKELONG
static volatile LONG cursor_wanted;

// ---- the picture

static void free_picture(void) {
    if (picture.dc) {
        SelectObject(picture.dc, picture.old_bitmap);
        DeleteObject(picture.bitmap);
        DeleteDC(picture.dc);
    }
    picture = (Picture){0};
}

// Has room for more than asked, so that a window that is being resized does not need new memory for
// every step.
static void make_picture(int width, int height) {
    enum { STEP = 256 };
    width = (width + STEP - 1) / STEP * STEP;
    height = (height + STEP - 1) / STEP * STEP;
    if (picture.dc && picture.width == width && picture.height == height) return;
    free_picture();
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof info.bmiHeader,
                                     .biWidth = width,
                                     .biHeight = -height,
                                     .biPlanes = 1,
                                     .biBitCount = 32}};
    void *pixels = NULL;
    picture.dc = CreateCompatibleDC(NULL);
    picture.bitmap = picture.dc
                         ? CreateDIBSection(picture.dc, &info, DIB_RGB_COLORS, &pixels, NULL, 0)
                         : NULL;
    if (!picture.bitmap || !pixels) {
        MessageBoxW(NULL, L"Out of memory for the window's picture.", desktop.class_name,
                    MB_ICONERROR);
        ExitProcess(1);
    }
    picture.old_bitmap = SelectObject(picture.dc, picture.bitmap);
    picture.pixels = pixels;
    picture.width = width;
    picture.height = height;
}

void window_apply_size(const Event *e) {
    the_window.width = e->w;
    the_window.height = e->h;
    the_window.scale = e->scale;
    mutex_lock(&picture_lock);
    make_picture(e->w, e->h);
    mutex_unlock(&picture_lock);
}

u32 *window_pixels(Window *w, int *stride) {
    (void)w;
    GdiFlush(); // the last frame's copying must be done
    *stride = picture.width;
    return picture.pixels;
}

static void copy_to_window(HDC to, RECT r) {
    if (picture.drawn)
        BitBlt(to, r.left, r.top, r.right - r.left, r.bottom - r.top, picture.dc, r.left, r.top,
               SRCCOPY);
}

static void show_job(void *arg);

void window_present(Window *w, const Rect *changed, size_t count) {
    const Rect all = {0, 0, w->width, w->height};
    if (!count) changed = &all, count = 1;
    HDC dc = GetDC(w->hwnd);
    mutex_lock(&picture_lock);
    picture.drawn = true;
    for (size_t i = 0; dc && i < count; i++) {
        Rect r = changed[i];
        copy_to_window(dc, (RECT){MAX(r.x, 0), MAX(r.y, 0), MIN(r.x + r.w, w->width),
                                  MIN(r.y + r.h, w->height)});
    }
    GdiFlush();
    mutex_unlock(&picture_lock);
    if (dc) ReleaseDC(w->hwnd, dc);
    if (wanted_size == MAKELONG(w->width, w->height)) SetEvent(size_drawn);
    if (!w->show_when_drawn) return;
    w->show_when_drawn = false;
    run_on_window_thread(show_job, w);
}

static void paint(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    mutex_lock(&picture_lock);
    if (dc) copy_to_window(dc, ps.rcPaint);
    GdiFlush();
    mutex_unlock(&picture_lock);
    EndPaint(hwnd, &ps);
}

// ---- the frame

// How far the invisible border reaches out of what one sees, where the mouse resizes the window.
static int border_size(int dpi) {
    return GetSystemMetricsForDpi(SM_CXSIZEFRAME, (UINT)dpi)
           + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, (UINT)dpi);
}

// The window's size for a client area of this one.
static SIZE outer_size(int width, int height, int dpi) {
    RECT r = {0, 0, width, height};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, (UINT)dpi);
    return (SIZE){r.right - r.left,
                  r.bottom}; // the title bar's height, above 0, is not added: that room is ours
}

// A taskbar that hides itself only comes back when the mouse can touch the screen's edge past our
// window.
static void leave_room_for_taskbar(HWND hwnd, RECT *r) {
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    if (!(SHAppBarMessage(ABM_GETSTATE, &(APPBARDATA){.cbSize = sizeof(APPBARDATA)})
          & ABS_AUTOHIDE))
        return;
    enum { GET_AUTO_HIDE_BAR_OF_MONITOR = 11, ROOM = 2 };
    for (UINT edge = ABE_LEFT; edge <= ABE_BOTTOM; edge++) {
        if (!SHAppBarMessage(GET_AUTO_HIDE_BAR_OF_MONITOR,
                             &(APPBARDATA){.cbSize = sizeof(APPBARDATA),
                                           .uEdge = edge,
                                           .rc = monitor.rcMonitor}))
            continue;
        if (edge == ABE_LEFT) r->left += ROOM;
        if (edge == ABE_TOP) r->top += ROOM;
        if (edge == ABE_RIGHT) r->right -= ROOM;
        if (edge == ABE_BOTTOM) r->bottom -= ROOM;
    }
}

// Turns the window's rectangle into that of the app's picture.
static LRESULT client_area(HWND hwnd, WPARAM w, LPARAM l) {
    RECT *r = (RECT *)l; // first in either structure that the message comes with
    LONG top = r->top;
    LRESULT result = DefWindowProcW(hwnd, WM_NCCALCSIZE, w, l);
    r->top = top;
    if (!IsZoomed(hwnd)) return result;
    r->top += border_size(
        (int)GetDpiForWindow(hwnd)); // a maximised window sticks out of the monitor by its borders
    leave_room_for_taskbar(hwnd, r);
    return result;
}

static LRESULT hit_test(HWND hwnd, WPARAM w, LPARAM l) {
    LRESULT hit = DefWindowProcW(hwnd, WM_NCHITTEST, w, l);
    if (hit != HTCLIENT) return hit;
    POINT at = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    ScreenToClient(hwnd, &at);
    enum { TOP_EDGE = 6, CORNER = 12 }; // points; the picture covers the border at this side
    int edge = MulDiv(TOP_EDGE, the_window.dpi, 96), corner = MulDiv(CORNER, the_window.dpi, 96);
    if (at.y < edge && !IsZoomed(hwnd))
        return at.x < corner                              ? HTTOPLEFT
               : at.x >= the_window.client_width - corner ? HTTOPRIGHT
                                                          : HTTOP;
    mutex_lock(&state_lock);
    Rect b = the_window.maximize_button;
    mutex_unlock(&state_lock);
    return at.x >= b.x && at.x < b.x + b.w && at.y >= b.y && at.y < b.y + b.h ? HTMAXBUTTON
                                                                              : HTCLIENT;
}

static void limit_size(MINMAXINFO *limits) {
    SIZE s = outer_size(MulDiv(the_window.min_width, the_window.dpi, 96),
                        MulDiv(the_window.min_height, the_window.dpi, 96), the_window.dpi);
    limits->ptMinTrackSize = (POINT){s.cx, s.cy};
}

void window_follow_theme(void) { // the thin line around the window
    enum { USE_IMMERSIVE_DARK_MODE = 20, SAME_BEFORE_WINDOWS_10_2004 = 19 };
    BOOL dark = desktop_prefers_dark();
    HWND hwnd = the_window.hwnd;
    if (hwnd && FAILED(DwmSetWindowAttribute(hwnd, USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark)))
        DwmSetWindowAttribute(hwnd, SAME_BEFORE_WINDOWS_10_2004, &dark, sizeof dark);
}

// ---- size and state

static void size_changed(HWND hwnd) {
    enum { PATIENCE_MS = 100 };
    Window *w = &the_window;
    RECT r;
    GetClientRect(hwnd, &r);
    int dpi = (int)GetDpiForWindow(hwnd);
    if (IsIconic(hwnd) || r.right <= 0 || r.bottom <= 0
        || (r.right == w->client_width && r.bottom == w->client_height && dpi == w->dpi))
        return;
    w->client_width = r.right;
    w->client_height = r.bottom;
    w->dpi = dpi;
    InterlockedExchange(&wanted_size, MAKELONG(r.right, r.bottom));
    ResetEvent(size_drawn);
    push_event((Event){.kind = EV_RESIZE, .w = r.right, .h = r.bottom, .scale = (float)dpi / 96});
    // The screen shows the new size when we return, so the app gets a moment to draw it. That keeps
    // the edges from trembling.
    if (IsWindowVisible(hwnd) && !main_thread_waits())
        wait_for_main_thread(size_drawn, PATIENCE_MS);
}

// In the sizes that the taskbar and the title bar use on this monitor.
static void make_icons(Window *w, UINT dpi) {
    if (!w->argb) return;
    HICON old[] = {w->icon, w->small_icon};
    w->icon = icon_from_picture(w->argb, w->picture_width, w->picture_height,
                                GetSystemMetricsForDpi(SM_CXICON, dpi));
    w->small_icon = icon_from_picture(w->argb, w->picture_width, w->picture_height,
                                      GetSystemMetricsForDpi(SM_CXSMICON, dpi));
    SendMessageW(w->hwnd, WM_SETICON, ICON_BIG, (LPARAM)w->icon);
    SendMessageW(w->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)w->small_icon);
    for (size_t i = 0; i < COUNT(old); i++)
        if (old[i]) DestroyIcon(old[i]);
}

static void update_state(HWND hwnd) {
    mutex_lock(&state_lock);
    WindowState before = state;
    state.visible = IsWindowVisible(hwnd);
    state.minimized = IsIconic(hwnd);
    if (!state.minimized) state.maximized = IsZoomed(hwnd);
    bool changed = before.visible != state.visible || before.minimized != state.minimized
                   || before.maximized != state.maximized;
    mutex_unlock(&state_lock);
    if (changed) push_event((Event){.kind = EV_STATE});
}

static void focus_changed(bool focused) {
    mutex_lock(&state_lock);
    state.focused = focused;
    mutex_unlock(&state_lock);
    push_event((Event){.kind = focused ? EV_FOCUS : EV_BLUR});
}

static bool set_cursor(void) {
    static const LPCWSTR names[CURSOR_COUNT] = {
        [CURSOR_ARROW] = IDC_ARROW,          [CURSOR_HAND] = IDC_HAND,
        [CURSOR_TEXT] = IDC_IBEAM,           [CURSOR_RESIZE_H] = IDC_SIZEWE,
        [CURSOR_RESIZE_V] = IDC_SIZENS,      [CURSOR_RESIZE_NWSE] = IDC_SIZENWSE,
        [CURSOR_RESIZE_NESW] = IDC_SIZENESW, [CURSOR_MOVE] = IDC_SIZEALL,
        [CURSOR_FORBIDDEN] = IDC_NO,
    };
    SetCursor(LoadCursorW(NULL, names[cursor_wanted])); // the system keeps these loaded
    return true;
}

static LRESULT CALLBACK window_procedure(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    LRESULT result;
    if (input_message(hwnd, message, w, l, &result)) return result;
    switch (message) {
    case WM_NCCALCSIZE: return client_area(hwnd, w, l);
    case WM_NCHITTEST: return hit_test(hwnd, w, l);
    case WM_NCACTIVATE: return DefWindowProcW(hwnd, message, w, -1); // -1: do not draw a title bar
    case WM_GETMINMAXINFO: limit_size((MINMAXINFO *)l); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: paint(hwnd); return 0;
    case WM_WINDOWPOSCHANGED:
        size_changed(hwnd);
        update_state(hwnd);
        return 0;
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)l; // the same size in points, as the system suggests
        SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        size_changed(hwnd);
        make_icons(&the_window, LOWORD(w));
        return 0;
    }
    case WM_SETFOCUS: focus_changed(true); return 0;
    case WM_KILLFOCUS: focus_changed(false); return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT || LOWORD(l) == HTMAXBUTTON) return set_cursor();
        break;
    case WM_CHANGE_CURSOR: {
        POINT at;
        bool over_us = GetCursorPos(&at) && WindowFromPoint(at) == hwnd
                       && SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(at.x, at.y)) == HTCLIENT;
        if (over_us || GetCapture() == hwnd) set_cursor();
        return 0;
    }
    case WM_BEGIN_DRAG: input_begin_drag(hwnd, w); return 0;
    case WM_SYSCOMMAND:
        if ((w & 0xFFF0) == SC_KEYMENU && l != ' ') return 0; // there is no menu bar to go to
        break;
    case WM_CLOSE: push_event((Event){.kind = EV_CLOSE}); return 0;
    default: break;
    }
    return DefWindowProcW(hwnd, message, w, l);
}

// ---- opening and closing

bool window_register_class(Err *err) {
    WNDCLASSEXW c = {.cbSize = sizeof c,
                     .style = CS_DBLCLKS,
                     .lpfnWndProc = window_procedure,
                     .hInstance = desktop.program,
                     .lpszClassName = desktop.class_name};
    c.hIcon = LoadIconW(desktop.program,
                        MAKEINTRESOURCEW(1)); // the program's own, NULL when it has none
    if (RegisterClassExW(&c) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) return true;
    return fail(err, "Cannot register the window class (error %lu)", GetLastError());
}

typedef struct {
    const WindowOptions *options;
    const wchar_t *title;
    DWORD error;
} OpenJob;

static void open_job(void *arg) {
    OpenJob *j = arg;
    Window *w = &the_window;
    const WindowOptions *o = j->options;
    *w = (Window){.min_width = o->min_width,
                  .min_height = o->min_height,
                  .dpi = 96,
                  .show_when_drawn = !o->hidden};
    HWND hwnd = CreateWindowExW(0, desktop.class_name, j->title, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                CW_USEDEFAULT, 0, 0, NULL, NULL, desktop.program, NULL);
    if (!hwnd) {
        j->error = GetLastError();
        return;
    }
    w->dpi = (int)GetDpiForWindow(hwnd);
    SIZE size = outer_size(MulDiv(o->width, w->dpi, 96), MulDiv(o->height, w->dpi, 96), w->dpi);
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    RECT r, *work = &monitor.rcWork;
    GetWindowRect(hwnd, &r);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                        &monitor)) { // never larger than the monitor, nor past its edge
        size.cx = MIN(size.cx, work->right - work->left);
        size.cy = MIN(size.cy, work->bottom - work->top);
        r.left = MAX(MIN(r.left, work->right - size.cx), work->left);
        r.top = MAX(MIN(r.top, work->bottom - size.cy), work->top);
    }
    w->hwnd = hwnd;
    window_follow_theme();
    SetWindowPos(hwnd, NULL, r.left, r.top, size.cx, size.cy,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    size_changed(hwnd);
}

Window *window_open(const WindowOptions *o, Err *err) {
    Window *w = &the_window;
    if (w->hwnd) return fail(err, "The window is already open"), NULL;
    if (!size_drawn) size_drawn = CreateEventW(NULL, FALSE, FALSE, NULL);
    Arena a = {0};
    OpenJob j = {.options = o, .title = utf16(&a, o->title)};
    state = (WindowState){0};
    run_on_window_thread(open_job, &j);
    arena_release(&a);
    if (!w->hwnd) return fail(err, "Cannot create the window (error %lu)", j.error), NULL;
    state.visible = !o->hidden; // it appears with its first picture
    window_apply_size(
        &(Event){.w = w->client_width, .h = w->client_height, .scale = (float)w->dpi / 96});
    return w;
}

static void close_job(void *arg) {
    Window *w = arg;
    DestroyWindow(w->hwnd);
    if (w->icon) DestroyIcon(w->icon);
    if (w->small_icon) DestroyIcon(w->small_icon);
    arena_release(&w->picture);
}
void window_close(Window *w) {
    if (!w || !w->hwnd) return;
    dialog_cancel();
    run_on_window_thread(close_job, w);
    free_picture();
    *w = (Window){0};
}

float window_scale(const Window *w) {
    return w->scale;
}
void window_size(const Window *w, int *width, int *height) {
    *width = w->width;
    *height = w->height;
}
WindowState window_state(const Window *w) {
    (void)w;
    mutex_lock(&state_lock);
    WindowState now = state;
    mutex_unlock(&state_lock);
    return now;
}
void *window_native(const Window *w) {
    return w->hwnd;
}

// ---- what the app asks of it

static void show_job(void *arg) {
    Window *w = arg;
    ShowWindow(w->hwnd, IsIconic(w->hwnd) ? SW_RESTORE : SW_SHOW);
    UpdateWindow(w->hwnd);
    SetForegroundWindow(w->hwnd);
}
void window_show(Window *w) {
    w->show_when_drawn = false;
    run_on_window_thread(show_job, w);
}

static void hide_job(void *arg) {
    Window *w = arg;
    ShowWindow(w->hwnd, SW_HIDE);
    update_state(w->hwnd); // no news comes when it had not been shown yet
}
void window_hide(Window *w) {
    w->show_when_drawn = false;
    run_on_window_thread(hide_job, w);
}

// Not run_on_window_thread() here: the system shows an animation, and the new size waits for the
// app to draw it.
void window_minimize(Window *w) {
    PostMessageW(w->hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
}
void window_toggle_maximize(Window *w) {
    PostMessageW(w->hwnd, WM_SYSCOMMAND, IsZoomed(w->hwnd) ? SC_RESTORE : SC_MAXIMIZE, 0);
}

void window_start_move(Window *w) {
    PostMessageW(w->hwnd, WM_BEGIN_DRAG, HTCAPTION, 0);
}
void window_start_resize(Window *w, Edge edge) {
    static const WPARAM hits[] = {[EDGE_TOP] = HTTOP,
                                  [EDGE_BOTTOM] = HTBOTTOM,
                                  [EDGE_LEFT] = HTLEFT,
                                  [EDGE_RIGHT] = HTRIGHT,
                                  [EDGE_TOP_LEFT] = HTTOPLEFT,
                                  [EDGE_TOP_RIGHT] = HTTOPRIGHT,
                                  [EDGE_BOTTOM_LEFT] = HTBOTTOMLEFT,
                                  [EDGE_BOTTOM_RIGHT] = HTBOTTOMRIGHT};
    if (edge != EDGE_NONE) PostMessageW(w->hwnd, WM_BEGIN_DRAG, hits[edge], 0);
}

void window_set_cursor(Window *w, Cursor c) {
    if (InterlockedExchange(&cursor_wanted, (LONG)c) != (LONG)c)
        PostMessageW(w->hwnd, WM_CHANGE_CURSOR, 0, 0);
}

void window_set_maximize_button(Window *w, Rect r) {
    mutex_lock(&state_lock);
    w->maximize_button = r;
    mutex_unlock(&state_lock);
}

typedef struct {
    const u32 *argb;
    int width, height;
} IconJob;
static void icon_job(void *arg) {
    IconJob *j = arg;
    Window *w = &the_window;
    size_t pixels = (size_t)j->width * (size_t)j->height;
    arena_reset(&w->picture);
    w->argb = memcpy(NEW_ARRAY(&w->picture, u32, pixels), j->argb, pixels * sizeof *j->argb);
    w->picture_width = j->width;
    w->picture_height = j->height;
    make_icons(w, (UINT)w->dpi);
}
void window_set_icon(Window *w, const u32 *argb, int width, int height) {
    (void)w;
    run_on_window_thread(icon_job, &(IconJob){argb, width, height});
}
