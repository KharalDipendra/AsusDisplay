// What the window makes of the messages that Windows sends it, and what it answers. The messages
// are sent here, so it needs no person; a window is shown all the same.
#include "base/clock.h"
#include "base/error.h"
#include "base/text.h"
#include "base/thread.h"
#include "desktop/gamepad.h"
#include "desktop/tray.h"
#include "desktop/windows/windows_desktop.h"
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>

static Window *window;
static HWND hwnd, helper;
static int failures;

#define CHECK(what) check(what, #what, __LINE__)
static void check(bool ok, const char *what, int line) {
    if (ok) return;
    printf("FAIL line %d: %s\n", line, what);
    failures++;
}

// ---- events

static void forget_events(void) {
    DesktopEvent e;
    while (desktop_next_event(&e, 30) && e.kind != EV_NONE) {
    }
}

// The next event of this kind. EV_NONE when there is none for a while.
static DesktopEvent next(DesktopEventKind kind, int timeout_ms) {
    DesktopEvent e;
    u64 end = now_ms() + (u64)timeout_ms;
    while (desktop_next_event(&e, 20)) {
        if (e.kind == kind) return e;
        if (e.kind == EV_NONE && now_ms() >= end) break;
    }
    return (DesktopEvent){.kind = EV_NONE};
}

// Sends a message to the window and returns the event of this kind that it made.
static DesktopEvent after(UINT message, WPARAM w, LPARAM l, DesktopEventKind kind) {
    forget_events();
    SendMessageW(hwnd, message, w, l);
    return next(kind, 0);
}

static LPARAM on_screen(int x, int y) {
    POINT at = {x, y};
    ClientToScreen(hwnd, &at);
    return MAKELPARAM(at.x, at.y);
}

// ---- keys and text

static void test_keys(void) {
    enum { HELD = 1 << 30 };
    DesktopEvent e = after(WM_KEYDOWN, 'A', 1, EV_KEY_DOWN);
    CHECK(e.key.code == 'A' && !e.key.mods && !e.key.repeat);
    e = after(WM_KEYDOWN, VK_F5, 1 | HELD, EV_KEY_DOWN);
    CHECK(e.key.code == KEY_F5 && e.key.repeat);
    e = after(WM_KEYUP, VK_PRIOR, 1 | HELD, EV_KEY_UP);
    CHECK(e.key.code == KEY_PAGE_UP && !e.key.repeat);
    CHECK(after(WM_KEYDOWN, VK_OEM_COMMA, 1, EV_KEY_DOWN).key.code == ',');
    CHECK(after(WM_KEYDOWN, VK_PROCESSKEY, 1, EV_KEY_DOWN).kind == EV_NONE);
    CHECK(after(WM_SYSKEYDOWN, VK_F10, 1, EV_KEY_DOWN).key.code == KEY_F10);
    CHECK(after(WM_SYSKEYDOWN, VK_F4, 1, EV_KEY_DOWN).key.code == KEY_F4);
    for (int key = 1; key <= KEY_F12; key++)
        if (key_to_virtual(key))
            CHECK(after(WM_KEYDOWN, (WPARAM)key_to_virtual(key), 1, EV_KEY_DOWN).key.code == key);
    CHECK(key_to_virtual(KEY_NONE) == 0 && key_to_virtual('Q') == 'Q'
          && key_to_virtual(KEY_ENTER) == VK_RETURN);
}

static void test_text(void) {
    CHECK(str_eq(after(WM_CHAR, 'a', 1, EV_TEXT).text, "a"));
    CHECK(str_eq(after(WM_CHAR, 0x20AC, 1, EV_TEXT).text, "\xE2\x82\xAC"));
    CHECK(after(WM_CHAR, 0xD83D, 1, EV_TEXT).kind == EV_NONE);
    CHECK(str_eq(after(WM_CHAR, 0xDE00, 1, EV_TEXT).text, "\xF0\x9F\x98\x80"));
    CHECK(after(WM_CHAR, 0xDE00, 1, EV_TEXT).kind == EV_NONE); // half a character
    CHECK(after(WM_CHAR, '\r', 1, EV_TEXT).kind == EV_NONE);
    CHECK(after(WM_CHAR, 127, 1, EV_TEXT).kind == EV_NONE);
}

// ---- the mouse

static void test_mouse(void) {
    after(WM_MOUSELEAVE, 0, 0, EV_NONE);
    DesktopEvent e = after(WM_MOUSEMOVE, 0, MAKELPARAM(50, 60), EV_MOUSE_MOVE);
    CHECK(e.mouse.x == 50 && e.mouse.y == 60);
    CHECK(after(WM_MOUSEMOVE, 0, MAKELPARAM(50, 60), EV_MOUSE_MOVE).kind == EV_NONE);
    e = after(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(51, 61), EV_MOUSE_DOWN);
    CHECK(e.mouse.x == 51 && e.mouse.y == 61 && e.mouse.button == MOUSE_LEFT
          && e.mouse.clicks == 1);
    e = after(WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(-5, -6), EV_MOUSE_MOVE);
    CHECK(e.mouse.x == -5 && e.mouse.y == -6);
    e = after(WM_LBUTTONUP, 0, MAKELPARAM(52, 62), EV_MOUSE_UP);
    CHECK(e.mouse.x == 52 && e.mouse.y == 62 && e.mouse.button == MOUSE_LEFT);
    e = after(WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(52, 62), EV_MOUSE_DOWN);
    CHECK(e.mouse.button == MOUSE_LEFT && e.mouse.clicks == 2);
    after(WM_LBUTTONUP, 0, MAKELPARAM(52, 62), EV_MOUSE_UP);
    CHECK(after(WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(1, 2), EV_MOUSE_DOWN).mouse.button
          == MOUSE_RIGHT);
    CHECK(after(WM_RBUTTONUP, 0, MAKELPARAM(1, 2), EV_MOUSE_UP).mouse.button == MOUSE_RIGHT);
    CHECK(after(WM_MBUTTONDOWN, MK_MBUTTON, MAKELPARAM(1, 2), EV_MOUSE_DOWN).mouse.button
          == MOUSE_MIDDLE);
    CHECK(after(WM_MBUTTONUP, 0, MAKELPARAM(1, 2), EV_MOUSE_UP).mouse.button == MOUSE_MIDDLE);
    CHECK(after(WM_XBUTTONDOWN, MAKEWPARAM(MK_XBUTTON1, XBUTTON1), 0, EV_MOUSE_DOWN).mouse.button
          == MOUSE_BACK);
    CHECK(after(WM_XBUTTONUP, MAKEWPARAM(0, XBUTTON2), 0, EV_MOUSE_UP).mouse.button
          == MOUSE_FORWARD);
    CHECK(SendMessageW(hwnd, WM_XBUTTONUP, MAKEWPARAM(0, XBUTTON1), 0) == TRUE);
    CHECK(after(WM_MOUSELEAVE, 0, 0, EV_MOUSE_LEAVE).kind == EV_MOUSE_LEAVE);
}

// Holds or releases Shift for the window's thread.
static void hold_shift(bool held) {
    DWORD other = GetWindowThreadProcessId(hwnd, NULL);
    BYTE keys[256] = {[VK_SHIFT] = held ? 0x80 : 0};
    CHECK(AttachThreadInput(GetCurrentThreadId(), other, TRUE));
    CHECK(SetKeyboardState(keys));
    AttachThreadInput(GetCurrentThreadId(), other, FALSE);
}

static void test_wheel(void) {
    DesktopEvent e = after(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), on_screen(70, 80), EV_WHEEL);
    CHECK(e.wheel.x == 70 && e.wheel.y == 80 && e.wheel.dy > 0 && e.wheel.dx == 0);
    float step = e.wheel.dy;
    e = after(WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)-30), on_screen(70, 80), EV_WHEEL);
    CHECK(e.wheel.dy == -step / 4);
    e = after(WM_MOUSEHWHEEL, MAKEWPARAM(0, WHEEL_DELTA), on_screen(70, 80), EV_WHEEL);
    CHECK(e.wheel.dx > 0 && e.wheel.dy == 0 && !e.wheel.mods);
    hold_shift(true);
    e = after(WM_MOUSEWHEEL, MAKEWPARAM(MK_SHIFT, WHEEL_DELTA), on_screen(70, 80), EV_WHEEL);
    hold_shift(false);
    CHECK(e.wheel.dy == step && e.wheel.mods == MOD_SHIFT);
}

// ---- the frame

static void test_frame(void) {
    int width, height;
    window_size(window, &width, &height);
    window_set_maximize_button(window, (Rect){width - 92, 0, 46, 32});
    CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, on_screen(width / 2, height / 2)) == HTCLIENT);
    CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, on_screen(width - 80, 20)) == HTMAXBUTTON);
    CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, on_screen(width / 2, 2)) == HTTOP);
    CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, on_screen(3, 2)) == HTTOPLEFT);
    CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, on_screen(width - 3, 2)) == HTTOPRIGHT);
    // For the app the button is a place in the window like any other.
    DesktopEvent e = after(WM_NCMOUSEMOVE, HTMAXBUTTON, on_screen(width - 80, 20), EV_MOUSE_MOVE);
    CHECK(e.mouse.x == width - 80 && e.mouse.y == 20);
    e = after(WM_NCLBUTTONDOWN, HTMAXBUTTON, on_screen(width - 80, 20), EV_MOUSE_DOWN);
    CHECK(e.mouse.x == width - 80 && e.mouse.y == 20 && e.mouse.clicks == 1);
    CHECK(after(WM_NCLBUTTONUP, HTMAXBUTTON, on_screen(width - 80, 20), EV_MOUSE_UP).kind
          == EV_MOUSE_UP);
    CHECK(after(WM_NCMOUSELEAVE, 0, 0, EV_MOUSE_LEAVE).kind == EV_MOUSE_LEAVE);
}

static void test_size(void) {
    RECT outer, client;
    MINMAXINFO limits = {0};
    SendMessageW(hwnd, WM_GETMINMAXINFO, 0, (LPARAM)&limits);
    GetWindowRect(hwnd, &outer);
    GetClientRect(hwnd, &client);
    int frame_width = (int)(outer.right - outer.left - client.right);
    float scale = window_scale(window);
    CHECK(limits.ptMinTrackSize.x == (int)(400 * scale) + frame_width);

    forget_events();
    SetWindowPos(hwnd, NULL, 0, 0, outer.right - outer.left + 40, outer.bottom - outer.top + 30,
                 SWP_NOMOVE | SWP_NOZORDER);
    DesktopEvent e = next(EV_RESIZE, 0);
    CHECK(e.resize.width == client.right + 40 && e.resize.height == client.bottom + 30
          && e.resize.scale == scale);
    int width, height, stride;
    window_size(window, &width, &height);
    CHECK(width == e.resize.width && height == e.resize.height && window_pixels(window, &stride)
          && stride >= width);

    RECT smaller = {outer.left, outer.top, outer.right, outer.bottom};
    e = after(WM_DPICHANGED, MAKEWPARAM(96, 96), (LPARAM)&smaller, EV_RESIZE);
    CHECK(e.resize.width == client.right && e.resize.height == client.bottom);
}

static void test_state(void) {
    forget_events();
    window_toggle_maximize(window);
    CHECK(next(EV_STATE, 2000).kind == EV_STATE && window_state(window).maximized);
    CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, on_screen(300, 2)) == HTCLIENT); // no edge to pull at
    window_toggle_maximize(window);
    CHECK(next(EV_STATE, 2000).kind == EV_STATE && !window_state(window).maximized);
    window_hide(window);
    CHECK(!window_state(window).visible);
    window_show(window);
    CHECK(window_state(window).visible);
    CHECK(after(WM_CLOSE, 0, 0, EV_CLOSE).kind == EV_CLOSE && IsWindow(hwnd));
}

// ---- the clipboard

static void hold_clipboard(void *opened) {
    if (!OpenClipboard(NULL)) return;
    SetEvent(opened);
    Sleep(60);
    CloseClipboard();
}

static void test_clipboard(void) {
    Arena a = {0};
    HANDLE opened = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread other;
    if (thread_start(&other, hold_clipboard, opened)) {
        WaitForSingleObject(opened, 2000);
        clipboard_set("one\ntwo\xC3\xA9"); // waits until the other one is done with it
        thread_join(other);
    }
    CHECK(str_eq(clipboard_get(&a), "one\ntwo\xC3\xA9"));
    OpenClipboard(NULL);
    HANDLE memory = GetClipboardData(CF_UNICODETEXT);
    CHECK(memory && !wcscmp(GlobalLock(memory), L"one\r\ntwo\x00E9"));
    if (memory) GlobalUnlock(memory);
    CloseClipboard();
    CloseHandle(opened);
    arena_release(&a);
}

// ---- news from the system

static void test_news(void) {
    forget_events();
    SendMessageW(helper, WM_POWERBROADCAST, PBT_APMSUSPEND, 0);
    CHECK(next(EV_SLEEP, 0).kind == EV_SLEEP);
    SendMessageW(helper, WM_POWERBROADCAST, PBT_APMSUSPEND, 0);
    CHECK(next(EV_SLEEP, 0).kind == EV_NONE); // the same news again
    SendMessageW(helper, WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC, 0);
    CHECK(next(EV_RESUME, 0).kind == EV_RESUME);
    SendMessageW(helper, WM_POWERBROADCAST, PBT_APMRESUMESUSPEND, 0);
    CHECK(next(EV_RESUME, 0).kind == EV_NONE);
    SendMessageW(helper, WM_DISPLAYCHANGE, 32, 0);
    CHECK(next(EV_DISPLAYS, 0).kind == EV_DISPLAYS);
    SendMessageW(helper, WM_HOTKEY, 7, 0);
    CHECK(next(EV_HOTKEY, 0).shortcut == 7);

    static const wchar_t KEY[] =
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    DWORD light = desktop_prefers_dark();
    bool before = desktop_prefers_dark();
    RegSetKeyValueW(HKEY_CURRENT_USER, KEY, L"AppsUseLightTheme", REG_DWORD, &light, sizeof light);
    SendMessageW(helper, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
    CHECK(next(EV_THEME, 0).kind == EV_THEME && desktop_prefers_dark() != before);
    SendMessageW(helper, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
    CHECK(next(EV_THEME, 0).kind == EV_NONE);
}

static void test_shortcuts(void) {
    Err err = {""};
    CHECK(hotkey_register(3, MOD_CTRL | MOD_ALT, 'K', &err));
    CHECK(!RegisterHotKey(NULL, 1, MOD_CONTROL | 1 | MOD_NOREPEAT, 'K')); // it is taken
    CHECK(!hotkey_register(4, MOD_CTRL | MOD_ALT, 'K', &err)
          && str_ends(err.msg, "is already used by another program"));
    hotkey_unregister(3);
    CHECK(RegisterHotKey(NULL, 1, MOD_CONTROL | 1, 'K') && UnregisterHotKey(NULL, 1));
    CHECK(!hotkey_register(5, MOD_CTRL, 999, &err) && str_ends(err.msg, "is not on this keyboard"));
}

// ---- the tray

enum { TRAY_MESSAGE = WM_APP + 100, TRAY_ID = 1 };

static bool icon_is_there(void) {
    NOTIFYICONDATAW data = {.cbSize = sizeof data, .hWnd = helper, .uID = TRAY_ID};
    return Shell_NotifyIconW(NIM_MODIFY, &data);
}

static void press_in_menu(void *unused) {
    (void)unused;
    HWND menu = NULL;
    for (int i = 0; i < 100 && !menu; i++, Sleep(20))
        menu = FindWindowW(L"#32768", NULL);
    static const WPARAM keys[] = {VK_DOWN, VK_DOWN, VK_RETURN};
    for (size_t i = 0; i < COUNT(keys); i++, Sleep(50))
        PostMessageW(helper, WM_KEYDOWN, keys[i], 1);
}

static void test_tray(void) {
    enum { SIZE = 32 };
    static u32 picture[SIZE * SIZE];
    for (size_t i = 0; i < COUNT(picture); i++)
        picture[i] = 0xFF336699;
    const TrayItem items[] = {{.id = 1, .label = "Light & sound"},
                              {.separator = true},
                              {.id = 2, .label = "Second", .mark = MARK_CHECK, .checked = true},
                              {.label = "More"},
                              {.id = 3, .label = "Deeper", .depth = 1}};
    const TrayText text = {"Name", "Heading", "Text"};
    if (!tray_show(picture, SIZE, text, items, COUNT(items))) {
        printf("no taskbar here: the tray icon was not tested\n");
        return;
    }
    CHECK(icon_is_there());
    NOTIFYICONDATAW data = {.cbSize = sizeof data, .hWnd = helper, .uID = TRAY_ID};
    Shell_NotifyIconW(NIM_DELETE, &data); // as when the taskbar crashes
    CHECK(!icon_is_there());
    SendMessageW(helper, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0);
    CHECK(icon_is_there());

    forget_events();
    SendMessageW(helper, TRAY_MESSAGE, 0, NIN_SELECT);
    CHECK(next(EV_TRAY_CLICK, 0).kind == EV_TRAY_CLICK);
    Thread presser;
    if (thread_start(&presser, press_in_menu, NULL)) {
        PostMessageW(helper, TRAY_MESSAGE, MAKEWPARAM(200, 200), WM_CONTEXTMENU);
        CHECK(next(EV_TRAY_MENU, 5000).tray_item == 2);
        thread_join(presser);
    }
    CHECK(notify("Title", ""));
    tray_hide();
    CHECK(!icon_is_there());
    CHECK(notify("Title", "Text") && icon_is_there()); // an icon only for as long as it lasts
    SendMessageW(helper, TRAY_MESSAGE, 0, MAKELPARAM(NIN_BALLOONTIMEOUT, 0));
    CHECK(!icon_is_there());
}

// ---- overlays and icons

static void test_overlays(void) {
    const Rect screen = {100, 50, 800, 600};
    const BadgeColors colors = {0x102030, 0xFF0000, 0xFFFFFF};
    overlay_identify(screen, 1, colors);
    HWND badge = FindWindowW(L"AsusDisplayBadge", NULL);
    RECT at;
    CHECK(badge && IsWindowVisible(badge) && GetWindowRect(badge, &at));
    CHECK(at.left > screen.x && at.bottom < screen.y + screen.h
          && at.bottom > screen.y + screen.h - 60);
    HDC dc = GetDC(badge);
    UpdateWindow(badge);
    Sleep(100);
    CHECK(GetPixel(dc, 0, 0) == RGB(0xFF, 0, 0) && GetPixel(dc, 5, 5) == RGB(0x10, 0x20, 0x30));
    ReleaseDC(badge, dc);
    Sleep(2300);
    CHECK(!IsWindow(badge));

    overlay_target_mode(&screen);
    HWND veil = FindWindowW(L"AsusDisplayTargetVeil", NULL);
    CHECK(veil && IsWindowVisible(veil) && WindowFromPoint((POINT){500, 300}) != veil);
    overlay_target_mode(&screen);
    CHECK(FindWindowW(L"AsusDisplayTargetVeil", NULL) == veil);
    overlay_target_mode(&(Rect){.w = 300, .h = 200});
    CHECK(!IsWindow(veil) && FindWindowW(L"AsusDisplayTargetVeil", NULL));
    overlay_target_mode(NULL);
    CHECK(!FindWindowW(L"AsusDisplayTargetVeil", NULL));
}

static void test_icon(void) {
    enum { CLEAR = 0x00FFFFFF, RED = 0xFFFF0000, BLUE = 0xFF0000FF };
    const u32 picture[4 * 2] = {RED, RED, BLUE, RED, CLEAR, CLEAR, BLUE, RED};
    HICON icon = icon_from_picture(picture, 4, 2, 2);
    ICONINFO info;
    CHECK(icon && GetIconInfo(icon, &info));
    u32 *pixels;
    HBITMAP copy = bitmap_of_pixels(NULL, 2, 2, &pixels);
    HDC from = CreateCompatibleDC(NULL), to = CreateCompatibleDC(NULL);
    SelectObject(from, info.hbmColor);
    HGDIOBJ old = SelectObject(to, copy);
    BitBlt(to, 0, 0, 2, 2, from, 0, 0, SRCCOPY);
    GdiFlush();
    CHECK((pixels[0] & 0xFFFFFF) == 0xFF0000); // see-through pixels lend it no colour
    CHECK((pixels[1] & 0xFFFFFF) == 0x7F007F);
    SelectObject(to, old);
    DeleteDC(from), DeleteDC(to);
    DeleteObject(copy), DeleteObject(info.hbmColor), DeleteObject(info.hbmMask);
    DestroyIcon(icon);
    CHECK(!icon_from_picture(picture, 4, 2, 0));
}

// ---- dialogs

static HWND wait_for_window(const wchar_t *title) {
    HWND found = NULL;
    for (int i = 0; i < 250 && !(found && IsWindowVisible(found)); i++, Sleep(20))
        found = FindWindowW(NULL, title);
    return found;
}

static void test_dialog(void) {
    const DialogOptions options = {DIALOG_SAVE_FILE, "Pick one", "profile.json", "json"};
    CHECK(dialog_open(&options));
    HWND box = wait_for_window(L"Pick one");
    CHECK(box && GetWindow(box, GW_OWNER) == hwnd);
    CHECK(!dialog_open(&options));
    window_present(window, NULL, 0); // the app goes on
    CHECK(next(EV_DIALOG, 100).kind == EV_NONE);
    PostMessageW(box, WM_CLOSE, 0, 0);
    CHECK(next(EV_DIALOG, 5000).kind == EV_DIALOG && !dialog_path());

    CHECK(dialog_open(
        &(DialogOptions){DIALOG_SAVE_FILE, "Pick two", "asusdisplay-test.json", "json"}));
    box = wait_for_window(L"Pick two");
    Sleep(300);
    PostMessageW(box, WM_COMMAND, IDOK, 0);
    CHECK(next(EV_DIALOG, 5000).kind == EV_DIALOG);
    CHECK(dialog_path() && str_ends(dialog_path(), "\\asusdisplay-test.json"));

    CHECK(dialog_open(&(DialogOptions){DIALOG_OPEN_FOLDER, "Pick three", NULL, NULL}));
    CHECK(wait_for_window(L"Pick three"));
    window_close(window); // takes the dialog along
    CHECK(next(EV_DIALOG, 5000).kind == EV_DIALOG);
    CHECK(!open_url("file:///c:/windows/notepad.exe"));
}

// ---- the gamepad

static void test_gamepad(void) {
    for (int round = 0; round < 2; round++) { // it can be switched off and on
        if (!gamepad_open()) {
            printf("no XInput here: gamepads were not tested\n");
            return;
        }
        Pad pad = {.start = true};
        u64 start = now_ms();
        gamepad_interrupt();
        gamepad_wait(&pad, -1);
        CHECK(now_ms() - start < 500 && pad.start); // nothing was read
        gamepad_close();
        gamepad_close();
    }
}

// ---- opening, closing and the end

static void open_window(void) {
    Err err = {""};
    const WindowOptions options = {.title = "Test caf\xC3\xA9",
                                   .width = 900,
                                   .height = 600,
                                   .min_width = 400,
                                   .min_height = 300};
    window = window_open(&options, &err);
    if (!window) {
        printf("window_open: %s\n", err.msg);
        exit(1);
    }
    hwnd = window_native(window);
    CHECK(!window_open(&options, &err));
    int stride;
    CHECK(!IsWindowVisible(hwnd)); // it appears with its first picture
    CHECK(window_state(window).visible);
    u32 *pixels = window_pixels(window, &stride);
    for (int i = 0; i < stride * 600; i++)
        pixels[i] = 0xFF204060;
    window_present(window, NULL, 0);
    CHECK(IsWindowVisible(hwnd));
}

// Closes the window while the window thread is in the middle of a message and gives the app time to
// draw the new size.
static void test_close_while_resizing(void) {
    for (int i = 0; i < 4; i++) {
        PostMessageW(hwnd, WM_SYSCOMMAND, SC_MAXIMIZE, 0);
        Sleep((DWORD)i * 15);
        u64 start = now_ms();
        window_close(window);
        CHECK(!IsWindow(hwnd) && now_ms() - start < 3000); // Wine itself can take two seconds
        open_window();
    }
}

// Windows waits with the end of the session until the app is done.
static void test_session_end(void) {
    forget_events();
    u64 start = now_ms();
    PostMessageW(helper, WM_ENDSESSION, TRUE, 0);
    CHECK(next(EV_QUIT, 1000).kind == EV_QUIT);
    clipboard_get(&(Arena){0}); // and what the app still asks of the window thread is done
    desktop_stop();
    CHECK(now_ms() - start < 2000);
}

int main(void) {
    Err err = {""};
    if (!desktop_start("asusdisplay-test", &err)) {
        printf("desktop_start: %s\n", err.msg);
        return 1;
    }
    helper = FindWindowW(L"AsusDisplayHelper", NULL);
    open_window();
    window_close(window);
    CHECK(!IsWindow(hwnd));
    open_window(); // a second one
    test_keys();
    test_text();
    test_mouse();
    test_wheel();
    test_frame();
    test_size();
    test_state();
    test_clipboard();
    test_news();
    test_shortcuts();
    test_tray();
    test_overlays();
    test_icon();
    test_gamepad();
    test_close_while_resizing();
    test_dialog();
    test_session_end();
    if (!failures) puts("done");
    return failures != 0;
}
