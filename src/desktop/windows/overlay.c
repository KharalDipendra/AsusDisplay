// The windows of overlay.h: a number on a screen, and a veil that darkens everything behind the
// window in use. The message loop of the window thread runs them.
#include "windows_desktop.h"
#include "base/types.h"
#include <string.h>

enum { TIMER_ID = 1 };

static HWND open_overlay(const wchar_t *class_name, WNDPROC procedure, DWORD extra_style, Rect at,
                         BYTE opacity) {
    enum { STYLE = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE };
    // Fails when the class exists already, which is fine.
    RegisterClassW(&(WNDCLASSW){.lpfnWndProc = procedure,
                                .lpszClassName = class_name,
                                .hInstance = desktop.program,
                                .hbrBackground = GetStockObject(BLACK_BRUSH)});
    HWND hwnd = CreateWindowExW(STYLE | extra_style, class_name, NULL, WS_POPUP, at.x, at.y, at.w,
                                at.h, NULL, NULL, desktop.program, NULL);
    if (hwnd) SetLayeredWindowAttributes(hwnd, 0, opacity, LWA_ALPHA);
    return hwnd;
}

// ---- a number on a screen

static COLORREF color_ref(u32 rgb) {
    return RGB(rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF);
}

static void paint_box(HDC dc, RECT area) {
    const BadgeColors *colors = &desktop.overlays.badge_colors;
    HBRUSH background = CreateSolidBrush(color_ref(colors->background));
    HBRUSH border = CreateSolidBrush(color_ref(colors->border));
    FillRect(dc, &area, background);
    FrameRect(dc, &area, border);
    DeleteObject(background);
    DeleteObject(border);
}

static void paint_number(HDC dc, RECT area, int number) {
    enum { HEIGHT = 72 };
    wchar_t text[16];
    int length = wsprintfW(text, L"%d", number);
    HFONT font = CreateFontW(HEIGHT, 0, 0, 0, FW_BOLD, 0, 0, 0, 0, 0, 0, 0, 0, L"Segoe UI");
    HGDIOBJ before = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color_ref(desktop.overlays.badge_colors.text));
    DrawTextW(dc, text, length, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, before);
    DeleteObject(font);
}

static void paint_badge(HWND hwnd) {
    PAINTSTRUCT paint;
    RECT area;
    HDC dc = BeginPaint(hwnd, &paint);
    GetClientRect(hwnd, &area);
    paint_box(dc, area);
    paint_number(dc, area, (int)GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    EndPaint(hwnd, &paint);
}

static LRESULT CALLBACK badge_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_PAINT: paint_badge(hwnd); return 0;
    case WM_TIMER: DestroyWindow(hwnd); return 0;
    default: return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

typedef struct {
    Rect screen;
    int number;
    BadgeColors colors;
} BadgeJob;

static void badge_job(void *job) {
    enum { SHOWN_MS = 2000, WIDTH = 180, HEIGHT = 110, MARGIN = 28, OPACITY = 224 };
    const BadgeJob *j = job;
    Rect at = {j->screen.x + MARGIN, j->screen.y + j->screen.h - MARGIN - HEIGHT, WIDTH, HEIGHT};
    HWND badge = open_overlay(L"AsusDisplayBadge", badge_procedure, WS_EX_TOPMOST, at, OPACITY);
    if (!badge) return;
    desktop.overlays.badge_colors = j->colors;
    SetWindowLongPtrW(badge, GWLP_USERDATA, j->number);
    ShowWindow(badge, SW_SHOWNOACTIVATE);
    SetTimer(badge, TIMER_ID, SHOWN_MS, NULL);
}

void overlay_identify(Rect screen, int number, BadgeColors colors) {
    run_on_window_thread(badge_job, &(BadgeJob){screen, number, colors});
}

// ---- the veil

// Directly behind the active window, so that everything else is behind the veil.
static void place_veil(void) {
    const Overlays *o = &desktop.overlays;
    HWND active = GetForegroundWindow();
    if (!active || active == o->veil) return;
    SetWindowPos(o->veil, active, o->veil_area.x, o->veil_area.y, o->veil_area.w, o->veil_area.h,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static LRESULT CALLBACK veil_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message != WM_TIMER) return DefWindowProcW(hwnd, message, wparam, lparam);
    KillTimer(hwnd, TIMER_ID);
    place_veil();
    return 0;
}

// The news can arrive before the window has been raised, so the veil follows a moment later.
static void CALLBACK active_window_changed(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG object,
                                           LONG child, DWORD thread, DWORD time) {
    enum { SETTLE_MS = 50 };
    (void)hook, (void)event, (void)hwnd, (void)object, (void)child, (void)thread, (void)time;
    if (desktop.overlays.veil) SetTimer(desktop.overlays.veil, TIMER_ID, SETTLE_MS, NULL);
}

static void close_veil(Overlays *o) {
    if (o->veil_hook) UnhookWinEvent(o->veil_hook);
    if (o->veil) DestroyWindow(o->veil);
    o->veil_hook = NULL;
    o->veil = NULL;
}

static void open_veil(Overlays *o, Rect screen) {
    enum { OPACITY = 112 };
    o->veil = open_overlay(L"AsusDisplayTargetVeil", veil_procedure, 0, screen, OPACITY);
    if (!o->veil) return;
    o->veil_area = screen;
    ShowWindow(o->veil, SW_SHOWNOACTIVATE);
    o->veil_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL,
                                   active_window_changed, 0, 0, WINEVENT_OUTOFCONTEXT);
    place_veil();
}

static bool same_place(Rect a, Rect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

typedef struct {
    const Rect *screen; // NULL: no veil
} VeilJob;

static void veil_job(void *job) {
    const Rect *screen = ((const VeilJob *)job)->screen;
    Overlays *o = &desktop.overlays;
    if (screen && o->veil && same_place(*screen, o->veil_area)) return;
    close_veil(o);
    if (screen) open_veil(o, *screen);
}

void overlay_target_mode(const Rect *screen) {
    run_on_window_thread(veil_job, &(VeilJob){screen});
}
