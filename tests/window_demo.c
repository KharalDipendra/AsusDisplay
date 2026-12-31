// Tries out the desktop layer. Without arguments it opens a window, checks what can be checked
// without a person, prints how long things take and leaves. With --stay it keeps running and prints
// every event:
//   drag the top bar, double-click it, use its three squares (minimise, maximise, close) and the
//   window's edges the row of squares shows each pointer; Ctrl+C and Ctrl+V copy and paste; Ctrl+O,
//   Ctrl+S and Ctrl+F open dialogs; Ctrl+N notifies; Ctrl+H hides the window (click the tray icon
//   to get it back); Ctrl+U opens a link; Ctrl+Q quits; Ctrl+Alt+K is system-wide
#include "base/clock.h"
#include "base/error.h"
#include "base/text.h"
#include "base/thread.h"
#include "desktop/tray.h"
#include "desktop/window.h"
#include <stdio.h>
#include <stdlib.h>

enum { BAR = 40, EDGE = 6, SQUARE = 40, ICON = 64 };
static Window *window;
static int failures;
static bool may_move; // the mouse went down on the top bar and has not moved yet

static void check(bool ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}
static int points(int n) {
    return (int)((float)n * window_scale(window));
}

// ---- drawing

static void fill(u32 *pixels, int stride, int width, int height, Rect r, u32 color) {
    for (int y = MAX(r.y, 0); y < MIN(r.y + r.h, height); y++)
        for (int x = MAX(r.x, 0); x < MIN(r.x + r.w, width); x++)
            pixels[y * stride + x] = color;
}
static Rect bar_button(int from_right) {
    int width, height;
    window_size(window, &width, &height);
    return (Rect){width - points(46) * from_right, 0, points(46), points(BAR)};
}
static Rect cursor_square(int i) {
    return (Rect){points(20 + i * (SQUARE + 10)), points(BAR + 30), points(SQUARE), points(SQUARE)};
}

static void draw(void) {
    int width, height, stride;
    window_size(window, &width, &height);
    u32 *p = window_pixels(window, &stride);
    bool dark = desktop_prefers_dark();
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            p[y * stride + x] = dark ? 0xFF202020
                                     : 0xFF000000 | (u32)(200 + x * 55 / width) << 16
                                           | (u32)(200 + y * 55 / height) << 8 | 230;
    fill(p, stride, width, height, (Rect){0, 0, width, points(BAR)}, 0xFF33415C);
    static const u32 colors[] = {0xFFE63946, 0xFF2A9D8F, 0xFFE9C46A};
    for (int i = 1; i <= 3; i++) {
        Rect b = bar_button(i);
        fill(p, stride, width, height,
             (Rect){b.x + points(16), b.y + points(13), points(14), points(14)}, colors[i - 1]);
    }
    for (int i = 0; i < CURSOR_COUNT; i++)
        fill(p, stride, width, height, cursor_square(i),
             0xFF000000 | 0x1F2F3F * (u32)(i + 1) % 0xFFFFFF);
    fill(p, stride, width, height, (Rect){0, 0, width, 1},
         0xFF000000); // a frame, to see that every edge is there
    fill(p, stride, width, height, (Rect){0, height - 1, width, 1}, 0xFF000000);
    fill(p, stride, width, height, (Rect){0, 0, 1, height}, 0xFF000000);
    fill(p, stride, width, height, (Rect){width - 1, 0, 1, height}, 0xFF000000);
    window_present(window, NULL, 0);
}

static const u32 *make_icon(void) {
    static u32 icon[ICON * ICON];
    for (int y = 0; y < ICON; y++)
        for (int x = 0; x < ICON; x++) {
            int dx = x - ICON / 2, dy = y - ICON / 2;
            icon[y * ICON + x] = dx * dx + dy * dy < 30 * 30   ? 0xFF2A9D8F
                                 : dx * dx + dy * dy < 32 * 32 ? 0x80E63946
                                                               : 0;
        }
    return icon;
}

// ---- the tour

static void show_tray(int chosen) {
    const TrayItem items[] = {
        {.label = "ASUS test_monitor \xE2\x80\x94 Brightness: 50%", .disabled = true},
        {.id = 1, .label = "Open / Hide"},
        {.separator = true},
        {.label = "Brightness"},
        {.id = 10, .label = "100%", .depth = 1, .mark = MARK_RADIO, .checked = chosen == 10},
        {.id = 11, .label = "50%", .depth = 1, .mark = MARK_RADIO, .checked = chosen == 11},
        {.id = 2, .label = "Light & sound", .checked = true, .mark = MARK_CHECK},
        {.id = 3, .label = "Quit"},
    };
    printf("tray: %s\n",
           tray_show(make_icon(), ICON, (TrayText){"Window demo", "Window demo", "Second line"},
                     items, COUNT(items))
               ? "shown"
               : "not available");
}

static void print_event(const DesktopEvent *e) {
    static const char *const names[] = {
        "NONE",     "CLOSE", "RESIZE",   "PAINT",      "MOUSE_MOVE", "MOUSE_LEAVE", "MOUSE_DOWN",
        "MOUSE_UP", "WHEEL", "KEY_DOWN", "KEY_UP",     "TEXT",       "FOCUS",       "BLUR",
        "STATE",    "THEME", "HOTKEY",   "TRAY_CLICK", "TRAY_MENU",  "TRAY_SCROLL", "DISPLAYS",
        "DIALOG",   "SLEEP", "RESUME",   "QUIT"};
    printf("%-11s", names[e->kind]);
    switch (e->kind) {
    case EV_RESIZE:
        printf(" %dx%d scale %.2f", e->resize.width, e->resize.height, (double)e->resize.scale);
        break;
    case EV_MOUSE_MOVE: printf(" at %d,%d", e->mouse.x, e->mouse.y); break;
    case EV_MOUSE_DOWN:
    case EV_MOUSE_UP:
        printf(" at %d,%d button %d clicks %d", e->mouse.x, e->mouse.y, e->mouse.button,
               e->mouse.clicks);
        break;
    case EV_WHEEL:
        printf(" at %d,%d dx %.3f dy %.3f", e->wheel.x, e->wheel.y, (double)e->wheel.dx,
               (double)e->wheel.dy);
        break;
    case EV_KEY_DOWN:
    case EV_KEY_UP:
        printf(" key %d", e->key.code);
        if (e->key.code > ' ' && e->key.code < 127) printf(" '%c'", e->key.code);
        printf(" mods %d%s", e->key.mods, e->key.repeat ? " repeat" : "");
        break;
    case EV_TEXT: printf(" \"%s\"", e->text); break;
    case EV_HOTKEY: printf(" id %d", e->shortcut); break;
    case EV_TRAY_MENU: printf(" id %d", e->tray_item); break;
    case EV_TRAY_SCROLL: printf(" steps %d", e->tray_steps); break;
    default: break;
    }
    if (e->kind == EV_THEME) printf(" dark %d", desktop_prefers_dark());
    if (e->kind == EV_STATE && window) {
        WindowState s = window_state(window);
        printf(" visible %d maximized %d minimized %d focused %d", s.visible, s.maximized,
               s.minimized, s.focused);
    }
    printf("\n");
    fflush(stdout);
}

static bool inside(Rect r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static Edge edge_at(int x, int y) {
    int width, height, e = points(EDGE);
    window_size(window, &width, &height);
    bool left = x < e, right = x >= width - e, top = y < e, bottom = y >= height - e;
    if (top) return left ? EDGE_TOP_LEFT : right ? EDGE_TOP_RIGHT : EDGE_TOP;
    if (bottom) return left ? EDGE_BOTTOM_LEFT : right ? EDGE_BOTTOM_RIGHT : EDGE_BOTTOM;
    return left ? EDGE_LEFT : right ? EDGE_RIGHT : EDGE_NONE;
}

static void mouse_moved(int x, int y) {
    if (may_move) window_start_move(window);
    may_move = false;
    static const Cursor edges[] = {CURSOR_ARROW,       CURSOR_RESIZE_V,    CURSOR_RESIZE_V,
                                   CURSOR_RESIZE_H,    CURSOR_RESIZE_H,    CURSOR_RESIZE_NWSE,
                                   CURSOR_RESIZE_NESW, CURSOR_RESIZE_NESW, CURSOR_RESIZE_NWSE};
    Cursor c = edges[edge_at(x, y)];
    for (int i = 0; i < CURSOR_COUNT; i++)
        if (inside(cursor_square(i), x, y)) c = (Cursor)i;
    window_set_cursor(window, c);
}

// False when the window should go.
static bool mouse_pressed(const DesktopEvent *e) {
    if (e->mouse.button != MOUSE_LEFT) return true;
    if (inside(bar_button(1), e->mouse.x, e->mouse.y)) return false;
    if (inside(bar_button(2), e->mouse.x, e->mouse.y))
        window_toggle_maximize(window);
    else if (inside(bar_button(3), e->mouse.x, e->mouse.y))
        window_minimize(window);
    else if (edge_at(e->mouse.x, e->mouse.y) != EDGE_NONE && !window_state(window).maximized)
        window_start_resize(window, edge_at(e->mouse.x, e->mouse.y));
    else if (e->mouse.y < points(BAR) && e->mouse.clicks == 2)
        window_toggle_maximize(window);
    else
        may_move = e->mouse.y < points(BAR);
    return true;
}

static bool shortcut(int key) {
    Arena a = {0};
    char *text = NULL;
    if (key == 'C') clipboard_set("from the demo: \xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
    if (key == 'V') printf("clipboard: %s\n", (text = clipboard_get(&a)) ? text : "(no text)");
    if (key == 'O')
        dialog_open(
            &(DialogOptions){DIALOG_OPEN_FILE, .title = "Open a profile", .filter = "json"});
    if (key == 'S')
        dialog_open(&(DialogOptions){DIALOG_SAVE_FILE, .title = "Save the profile",
                                     .name = "profile.json", .filter = "json"});
    if (key == 'F') dialog_open(&(DialogOptions){DIALOG_OPEN_FOLDER, .title = "A folder"});
    if (key == 'N') printf("notification: %d\n", notify("Window demo", "A notification"));
    if (key == 'U') printf("link: %d\n", open_url("https://example.com/"));
    if (key == 'H') window_hide(window);
    fflush(stdout);
    arena_release(&a);
    return key != 'Q';
}

static void stay(void) {
    Err err = {""};
    show_tray(11);
    if (!hotkey_register(7, MOD_CTRL | MOD_ALT, 'K', &err)) printf("shortcut: %s\n", err.msg);
    fflush(stdout);
    for (DesktopEvent e; desktop_next_event(&e, -1);) {
        print_event(&e);
        if (e.kind == EV_RESIZE || e.kind == EV_PAINT || e.kind == EV_THEME) draw();
        if (e.kind == EV_MOUSE_MOVE) mouse_moved(e.mouse.x, e.mouse.y);
        if (e.kind == EV_MOUSE_UP) may_move = false;
        if (e.kind == EV_TRAY_CLICK) window_show(window);
        if (e.kind == EV_DIALOG)
            printf("file: %s\n", dialog_path() ? dialog_path() : "(cancelled)");
        if (e.kind == EV_TRAY_MENU && e.tray_item >= 10) show_tray(e.tray_item);
        bool leave = e.kind == EV_CLOSE || e.kind == EV_QUIT
                     || (e.kind == EV_TRAY_MENU && e.tray_item == 3)
                     || (e.kind == EV_MOUSE_DOWN && !mouse_pressed(&e))
                     || (e.kind == EV_KEY_DOWN && e.key.mods == MOD_CTRL && !shortcut(e.key.code));
        if (leave) break;
    }
    tray_hide();
}

// ---- the checks

static bool wait_for(DesktopEventKind kind, int timeout_ms, DesktopEvent *out) {
    u64 end = now_ms() + (u64)timeout_ms;
    for (u64 now; (now = now_ms()) < end;) {
        if (!desktop_next_event(out, (int)(end - now))) return false;
        if (out->kind == kind) return true;
    }
    return false;
}

static void time_presents(void) {
    enum { ROUNDS = 200 };
    int stride;
    const Rect small = {100, 100, 60, 24};
    for (int whole = 1; whole >= 0; whole--) {
        u64 start = now_us();
        for (int i = 0; i < ROUNDS; i++) {
            window_present(window, &small, whole ? 0 : 1);
            window_pixels(window, &stride); // waits until the display server has it
        }
        printf("     %s present: %.1f us\n", whole ? "full" : "small",
               (double)(now_us() - start) / ROUNDS);
    }
}

static void wake_soon(void *unused) {
    (void)unused;
    sleep_ms(50);
    desktop_wake();
}

static void check_waiting(void) {
    DesktopEvent e;
    while (desktop_next_event(&e, 100) && e.kind != EV_NONE) {
    }
    u64 start = now_ms();
    check(desktop_next_event(&e, 60) && e.kind == EV_NONE && now_ms() - start >= 55,
          "a time-out returns EV_NONE, not early");
    Thread t;
    start = now_ms();
    bool started = thread_start(&t, wake_soon, NULL);
    check(started && desktop_next_event(&e, 5000) && e.kind == EV_NONE && now_ms() - start < 1000,
          "desktop_wake() from a thread ends the wait");
    if (started) thread_join(t);
}

static bool has_shortcuts(void) { // Wayland alone has none
#ifdef _WIN32
    return true;
#else
    return getenv("DISPLAY") != NULL;
#endif
}

static void check_all(u64 start) {
    DesktopEvent e;
    Err err = {""};
    Arena a = {0};
    int width, height;
    check(wait_for(EV_RESIZE, 3000, &e), "the first size arrives");
    draw();
    window_pixels(window, &(int){0});
    printf("     start to first picture: %.2f ms\n", (double)(now_us() - start) / 1000);
    window_size(window, &width, &height);
    check(width == points(900) && height == points(600), "the window has the size asked for");
    time_presents();
    clipboard_set("caf\xC3\xA9");
    check(str_eq(clipboard_get(&a), "caf\xC3\xA9"), "the clipboard gives back what was put there");
    check(hotkey_register(1, MOD_CTRL | MOD_ALT | MOD_SHIFT, KEY_F9, &err) || !has_shortcuts(),
          "a shortcut can be registered");
    hotkey_unregister(1);
    for (int c = 0; c < CURSOR_COUNT; c++)
        window_set_cursor(window, (Cursor)c);
    window_hide(window);
    check(!window_state(window).visible, "hiding");
    window_show(window);
    check(window_state(window).visible, "showing");
    check_waiting();
    arena_release(&a);
}

int main(int argc, char **argv) {
    Err err = {""};
#ifndef _WIN32
    if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) return puts("skipped: no display"), 0;
#endif
    u64 start = now_us();
    if (!desktop_start("asusdisplay", &err))
        return fprintf(stderr, "desktop_start: %s\n", err.msg), 1;
    u64 connected = now_us();
    window = window_open(&(WindowOptions){.title = "Window demo \xE2\x80\x94 caf\xC3\xA9",
                                          .width = 900,
                                          .height = 600,
                                          .min_width = 400,
                                          .min_height = 300},
                         &err);
    if (!window) return fprintf(stderr, "window_open: %s\n", err.msg), 1;
    printf("     desktop_start: %.2f ms, window_open: %.2f ms\n",
           (double)(connected - start) / 1000, (double)(now_us() - connected) / 1000);
    window_set_icon(window, make_icon(), ICON, ICON);
    if (argc > 1 && str_eq(argv[1], "--stay"))
        stay();
    else
        check_all(start);
    window_close(window);
    window = NULL;
    desktop_stop();
    if (!failures) puts("done");
    return failures != 0;
}
