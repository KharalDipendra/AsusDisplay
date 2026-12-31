// Two kinds of click-through windows that need no attention: a number on every screen, and a veil
// that darkens everything behind the active window. They live on the window thread, whose message
// loop runs them.
#include "service/worker.h"
#include "ui/theme.h"
#include "windows_desktop.h"
#include <string.h>

enum { OVERLAY_STYLE = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE };
enum { TIMER_ID = 1 };

static COLORREF color_ref(Color c) {
    return RGB(c >> 16 & 0xFF, c >> 8 & 0xFF, c & 0xFF);
}

static HWND open_overlay(const wchar_t *class_name, WNDPROC proc, DWORD extra_style, ScreenRect at,
                         BYTE opacity, void *data) {
    // Fails when the class exists already, which is fine.
    RegisterClassW(&(WNDCLASSW){
        .lpfnWndProc = proc,
        .lpszClassName = class_name,
        .hInstance = GetModuleHandleW(NULL),
        .hbrBackground = GetStockObject(BLACK_BRUSH),
    });
    HWND window = CreateWindowExW(OVERLAY_STYLE | extra_style, class_name, NULL, WS_POPUP, at.x,
                                  at.y, at.w, at.h, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!window) return NULL;
    SetWindowLongPtrW(window, GWLP_USERDATA, (LONG_PTR)data);
    SetLayeredWindowAttributes(window, 0, opacity, LWA_ALPHA);
    ShowWindow(window, SW_SHOWNOACTIVATE);
    return window;
}

// ---- a number on every screen

static void paint_badge(HWND window) {
    PAINTSTRUCT ps;
    RECT area;
    HDC dc = BeginPaint(window, &ps);
    GetClientRect(window, &area);
    HBRUSH background = CreateSolidBrush(color_ref(palette->surface)),
           border = CreateSolidBrush(color_ref(palette->accent));
    FillRect(dc, &area, background);
    FrameRect(dc, &area, border);
    DeleteObject(background);
    DeleteObject(border);

    HFONT font = CreateFontW(72, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0, 0, 0, L"Segoe UI");
    HGDIOBJ before = SelectObject(dc, font);
    wchar_t number[16];
    int length = wsprintfW(number, L"%d", (int)GetWindowLongPtrW(window, GWLP_USERDATA));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color_ref(palette->text));
    DrawTextW(dc, number, length, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, before);
    DeleteObject(font);
    EndPaint(window, &ps);
}

static LRESULT CALLBACK badge_proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_PAINT) {
        paint_badge(window);
        return 0;
    }
    if (message == WM_TIMER) {
        DestroyWindow(window);
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}

typedef struct {
    const OsDisplay *displays;
    size_t count;
} Screens;

static void show_badges(void *arg) {
    enum { SHOWN_MS = 2000, WIDTH = 180, HEIGHT = 110, MARGIN = 28, OPACITY = 224 };
    const Screens *s = arg;
    for (size_t i = 0; i < s->count; i++) {
        ScreenRect screen = s->displays[i].work_area;
        ScreenRect at = {screen.x + MARGIN, screen.y + screen.h - MARGIN - HEIGHT, WIDTH, HEIGHT};
        HWND badge = open_overlay(L"AsusDisplayBadge", badge_proc, WS_EX_TOPMOST, at, OPACITY,
                                  (void *)(i + 1));
        if (badge) SetTimer(badge, TIMER_ID, SHOWN_MS, NULL);
    }
}
void overlay_identify(const OsDisplay *displays, size_t count) {
    run_on_window_thread(show_badges, &(Screens){displays, count});
}

// ---- the veil

static struct {
    HWND window;
    HWINEVENTHOOK hook;
    ScreenRect area;
} veil;

// Directly behind the active window, so that everything else is behind the veil.
static void place_veil(void) {
    HWND active = GetForegroundWindow();
    if (!active || active == veil.window) return;
    SetWindowPos(veil.window, active, veil.area.x, veil.area.y, veil.area.w, veil.area.h,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static LRESULT CALLBACK veil_proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message != WM_TIMER) return DefWindowProcW(window, message, wp, lp);
    KillTimer(window, TIMER_ID);
    place_veil();
    return 0;
}

// The news can arrive before the window has been raised, so the veil follows a moment later.
static void CALLBACK on_foreground(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object,
                                   LONG child, DWORD thread, DWORD time) {
    enum { SETTLE_MS = 50 };
    (void)hook, (void)event, (void)window, (void)object, (void)child, (void)thread, (void)time;
    if (veil.window) SetTimer(veil.window, TIMER_ID, SETTLE_MS, NULL);
}

static void close_veil(void) {
    if (veil.hook) UnhookWinEvent(veil.hook);
    if (veil.window) DestroyWindow(veil.window);
    memset(&veil, 0, sizeof veil);
}

static bool same_area(const ScreenRect *a, const ScreenRect *b) {
    return a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h;
}

static void show_veil(void *arg) {
    enum { OPACITY = 112 };
    const ScreenRect *area = arg;
    if (area && veil.window && same_area(area, &veil.area)) return;
    close_veil();
    if (!area) return;
    veil.area = *area;
    veil.window = open_overlay(L"AsusDisplayTargetVeil", veil_proc, 0, *area, OPACITY, NULL);
    if (!veil.window) return;
    veil.hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL,
                                on_foreground, 0, 0, WINEVENT_OUTOFCONTEXT);
    place_veil();
}
// The window thread only reads it.
void overlay_target_mode(const ScreenRect *area) {
    run_on_window_thread(show_veil, (void *)area);
}
