// The window: opening and closing it, its messages, and what the app asks of it.
//
// It has every style of an ordinary window, so that Windows keeps giving it its shadow, rounded
// corners, snapping and animations, but the app's picture reaches up over the title bar. The
// invisible borders at the other three sides stay the system's.
#include "windows_desktop.h"
#include "base/error.h"
#include "base/utf16.h"

// ---- messages

static void dpi_changed(Window *w, UINT dpi, const RECT *suggested) {
    // The suggestion is the same size in points.
    SetWindowPos(w->hwnd, NULL, suggested->left, suggested->top, suggested->right - suggested->left,
                 suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
    window_size_changed(w);
    window_icon_make(w, dpi);
}

// Alt alone would go to a menu bar, which this window doesn't have, and then wait for a key there.
static bool goes_to_menu_bar(const MSG *m) {
    enum { COMMAND = 0xFFF0 }; // the lower bits are the system's own
    return (m->wParam & COMMAND) == SC_KEYMENU && m->lParam != ' ';
}

static bool window_message(Window *w, const MSG *m, LRESULT *answer) {
    switch (m->message) {
    case WM_PAINT: picture_paint(w); return true;
    case WM_ERASEBKGND: *answer = TRUE; return true; // the picture covers everything
    case WM_WINDOWPOSCHANGED:
        window_size_changed(w);
        window_state_changed(w);
        return true;
    case WM_DPICHANGED: dpi_changed(w, LOWORD(m->wParam), (const RECT *)m->lParam); return true;
    case WM_SETFOCUS: window_focus_changed(w, true); return true;
    case WM_KILLFOCUS: window_focus_changed(w, false); return true;
    case WM_SYSCOMMAND: return goes_to_menu_bar(m);
    case WM_CLOSE: push_event((DesktopEvent){.kind = EV_CLOSE}); return true;
    default: return false;
    }
}

// WM_NCCREATE is the first message that brings the Window along. The few before it get the system's
// own answer.
static void attach(HWND hwnd, const CREATESTRUCTW *created) {
    Window *w = created->lpCreateParams;
    w->hwnd = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)w);
}

static LRESULT CALLBACK window_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCCREATE) attach(hwnd, (const CREATESTRUCTW *)lparam);
    Window *w = (Window *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    const MSG m = {.hwnd = hwnd, .message = message, .wParam = wparam, .lParam = lparam};
    LRESULT answer = 0;
    if (w
        && (mouse_message(w, &m, &answer) || keyboard_message(w, &m)
            || frame_message(w, &m, &answer) || window_message(w, &m, &answer)))
        return answer;
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

bool window_register_class(Err *err) {
    WNDCLASSEXW c = {.cbSize = sizeof c,
                     .style = CS_DBLCLKS,
                     .lpfnWndProc = window_procedure,
                     .hInstance = desktop.program,
                     .hIcon = LoadIconW(desktop.program, PROGRAM_ICON),
                     .lpszClassName = desktop.name};
    if (RegisterClassExW(&c) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) return true;
    return fail(err, "Cannot register the window class (error %lu)", GetLastError());
}

// ---- opening

typedef struct {
    const WindowOptions *options;
    const wchar_t *title;
    DWORD error;
} OpenJob;

// Where Windows has put the window, but never larger than the monitor nor past its edge.
static RECT opening_place(HWND hwnd, SIZE size) {
    RECT r;
    GetWindowRect(hwnd, &r);
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const RECT *work = &monitor.rcWork;
        size.cx = MIN(size.cx, work->right - work->left);
        size.cy = MIN(size.cy, work->bottom - work->top);
        r.left = MAX(MIN(r.left, work->right - size.cx), work->left);
        r.top = MAX(MIN(r.top, work->bottom - size.cy), work->top);
    }
    return (RECT){r.left, r.top, r.left + size.cx, r.top + size.cy};
}

static void open_job(void *job) {
    OpenJob *j = job;
    const WindowOptions *o = j->options;
    Window *w = &desktop.window;
    *w = (Window){
        .min_width = o->min_width, .min_height = o->min_height, .dpi = USER_DEFAULT_SCREEN_DPI};
    HWND hwnd = CreateWindowExW(0, desktop.name, j->title, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                CW_USEDEFAULT, 0, 0, NULL, NULL, desktop.program, w);
    if (!hwnd) {
        j->error = GetLastError();
        w->hwnd = NULL;
        return;
    }
    // Only now is it known on which monitor it is, and so how large its points are.
    w->dpi = (int)GetDpiForWindow(hwnd);
    frame_follow_theme(w);
    RECT at = opening_place(
        hwnd, frame_outer_size(in_pixels(o->width, w->dpi), in_pixels(o->height, w->dpi), w->dpi));
    SetWindowPos(hwnd, NULL, at.left, at.top, at.right - at.left, at.bottom - at.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    window_size_changed(w);
    w->state.visible = !o->hidden; // it appears with its first picture
}

Window *window_open(const WindowOptions *o, Err *err) {
    Window *w = &desktop.window;
    if (w->hwnd) return fail(err, "The window is already open"), NULL;
    Arena a = {0};
    OpenJob j = {.options = o, .title = utf16(&a, o->title)};
    run_on_window_thread(open_job, &j);
    arena_release(&a);
    if (!w->hwnd) return fail(err, "Cannot create the window (error %lu)", j.error), NULL;
    w->show_when_drawn = !o->hidden;
    window_take_size(w, w->client_width, w->client_height, scale_of(w->dpi));
    return w;
}

// ---- closing

static void close_job(void *job) {
    Window *w = job;
    DestroyWindow(w->hwnd);
    w->hwnd = NULL;
    window_icon_free(&w->icon);
}

void window_close(Window *w) {
    if (!w || !w->hwnd) return;
    dialog_cancel();
    run_on_window_thread(close_job, w);
    picture_free(&w->picture);
}

// ---- what the app asks of it

void *window_native(const Window *w) {
    return w->hwnd;
}

static void show_job(void *job) {
    const Window *w = job;
    ShowWindow(w->hwnd, IsIconic(w->hwnd) ? SW_RESTORE : SW_SHOW);
    UpdateWindow(w->hwnd);
    SetForegroundWindow(w->hwnd);
}

void window_show(Window *w) {
    w->show_when_drawn = false;
    run_on_window_thread(show_job, w);
}

static void hide_job(void *job) {
    Window *w = job;
    ShowWindow(w->hwnd, SW_HIDE);
    window_state_changed(w); // Windows says nothing when it had not been shown yet
}

void window_hide(Window *w) {
    w->show_when_drawn = false;
    run_on_window_thread(hide_job, w);
}

// These two are requests and not jobs: the system shows an animation, and the new size waits for
// the app to draw it.
void window_minimize(Window *w) {
    PostMessageW(w->hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
}

void window_toggle_maximize(Window *w) {
    PostMessageW(w->hwnd, WM_SYSCOMMAND, IsZoomed(w->hwnd) ? SC_RESTORE : SC_MAXIMIZE, 0);
}
