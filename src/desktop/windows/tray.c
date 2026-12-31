// The icon in the notification area with its menu, and notifications. Notifications hang on an icon
// there, so without a tray icon one is added for as long as the notification lasts.
#include "windows_desktop.h"
#include "base/buf.h"
#include "base/utf16.h"
#include <shellapi.h>

enum { WM_TRAY = WM_APP + 100, ICON_ID = 1 };

typedef struct {
    int id;
    wchar_t *label;
    bool checked, separator, disabled;
    u8 depth, mark;
} MenuItem;

// For the window thread only.
static struct {
    Arena arena;
    MenuItem *items;
    size_t count;
    HICON icon;
    wchar_t tooltip[128];
    bool wanted; // the app shows a tray icon
    bool added;  // the taskbar has our icon
} tray;

// ---- icons

// The average of the pixels that the target pixel covers, so that a small icon made from a large
// picture stays smooth.
static u32 average(const u32 *argb, int width, RECT from) {
    u32 sum[4] = {0}, count = 0; // alpha, then the colours times alpha
    for (int y = from.top; y < from.bottom; y++)
        for (int x = from.left; x < from.right; x++, count++) {
            u32 p = argb[y * width + x], alpha = p >> 24;
            sum[0] += alpha;
            for (int c = 1; c < 4; c++)
                sum[c] += (p >> (24 - 8 * c) & 0xFF) * alpha;
        }
    u32 out = sum[0] / count << 24;
    for (int c = 1; c < 4 && sum[0]; c++)
        out |= sum[c] / sum[0] << (24 - 8 * c);
    return out;
}

HICON icon_from_picture(const u32 *argb, int width, int height, int size) {
    if (size <= 0 || width <= 0 || height <= 0) return NULL;
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof info.bmiHeader,
                                     .biWidth = size,
                                     .biHeight = -size,
                                     .biPlanes = 1,
                                     .biBitCount = 32}};
    void *pixels = NULL;
    HBITMAP color = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0),
            mask = CreateBitmap(size, size, 1, 1, NULL);
    HDC dc = CreateCompatibleDC(NULL); // all black: the colours' alpha says what is see-through
    if (dc && mask) {
        HGDIOBJ old = SelectObject(dc, mask);
        PatBlt(dc, 0, 0, size, size, BLACKNESS);
        SelectObject(dc, old);
    }
    if (dc) DeleteDC(dc);
    for (int y = 0; pixels && y < size; y++)
        for (int x = 0; x < size; x++) {
            RECT from = {x * width / size, y * height / size, (x + 1) * width / size,
                         (y + 1) * height / size};
            from.right = MAX(from.right, from.left + 1);
            from.bottom = MAX(from.bottom, from.top + 1);
            ((u32 *)pixels)[y * size + x] = average(argb, width, from);
        }
    HICON icon = color && mask ? CreateIconIndirect(
                                     &(ICONINFO){.fIcon = TRUE, .hbmMask = mask, .hbmColor = color})
                               : NULL;
    if (color) DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

// ---- the icon

static NOTIFYICONDATAW icon_data(UINT flags) {
    return (NOTIFYICONDATAW){.cbSize = sizeof(NOTIFYICONDATAW),
                             .hWnd = desktop.helper,
                             .uID = ICON_ID,
                             .uFlags = flags,
                             .uCallbackMessage = WM_TRAY,
                             .hIcon = tray.icon ? tray.icon
                                                : LoadIconW(desktop.program, MAKEINTRESOURCEW(1)),
                             .uVersion = NOTIFYICON_VERSION_4};
}

static bool put_icon(void) {
    NOTIFYICONDATAW data = icon_data(NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP);
    wcscpy(data.szTip, tray.tooltip);
    if (tray.added && Shell_NotifyIconW(NIM_MODIFY, &data)) return true;
    // A busy taskbar can add the icon and still answer too late, which counts as a failure. Then it
    // has one to change.
    tray.added = Shell_NotifyIconW(NIM_ADD, &data) || Shell_NotifyIconW(NIM_MODIFY, &data);
    if (tray.added) Shell_NotifyIconW(NIM_SETVERSION, &data);
    return tray.added;
}
static void remove_icon(void) {
    NOTIFYICONDATAW data = icon_data(0);
    if (tray.added) Shell_NotifyIconW(NIM_DELETE, &data);
    tray.added = false;
}

typedef struct {
    const u32 *argb;
    int size;
    const char *text;
    const TrayItem *items;
    size_t count;
    bool shown;
} ShowJob;

static wchar_t *menu_label(
    const char *text) { // "&" would underline the next letter, "&&" shows one
    Buf b = {.arena = &tray.arena};
    for (; *text; text++) {
        if (*text == '&') buf_putc(&b, '&');
        buf_putc(&b, *text);
    }
    return utf16(&tray.arena, buf_str(&b));
}

static void show_job(void *arg) {
    ShowJob *j = arg;
    arena_reset(&tray.arena);
    tray.count = j->count;
    tray.items = NEW_ARRAY(&tray.arena, MenuItem, j->count);
    for (size_t i = 0; i < j->count; i++) {
        const TrayItem *t = &j->items[i];
        tray.items[i] = (MenuItem){t->id,       menu_label(t->label ? t->label : ""),
                                   t->checked,  t->separator,
                                   t->disabled, t->depth,
                                   t->mark};
    }
    HICON old = tray.icon;
    tray.icon = icon_from_picture(j->argb, j->size, j->size,
                                  GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()));
    lstrcpynW(tray.tooltip, utf16(&tray.arena, j->text), COUNT(tray.tooltip));
    tray.wanted = true;
    j->shown = put_icon();
    if (old) DestroyIcon(old);
}
bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count) {
    ShowJob j = {argb, size, text.text, items, count, false};
    run_on_window_thread(show_job, &j);
    return j.shown;
}

static void hide_job(void *unused) {
    (void)unused;
    remove_icon();
    if (tray.icon) DestroyIcon(tray.icon);
    tray.icon = NULL;
    tray.wanted = false;
    tray.items = NULL;
    tray.count = 0;
    arena_release(&tray.arena);
}
void tray_hide(void) {
    run_on_window_thread(hide_job, NULL);
}

// ---- the menu

// Adds the items from *at on that are at least `depth` deep. An item's number in the menu is its
// place in the list, from 1.
static HMENU build_menu(size_t *at, u8 depth) {
    HMENU menu = CreatePopupMenu();
    while (*at < tray.count && tray.items[*at].depth >= depth) {
        const MenuItem *t = &tray.items[(*at)++];
        HMENU deeper = *at < tray.count && tray.items[*at].depth > depth
                           ? build_menu(at, (u8)(depth + 1))
                           : NULL;
        MENUITEMINFOW info = {.cbSize = sizeof info,
                              .fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID
                                       | (t->separator ? 0 : MIIM_STRING)
                                       | (deeper ? MIIM_SUBMENU : 0)};
        info.fType = (t->separator ? MFT_SEPARATOR : MFT_STRING)
                     | (t->mark == MARK_RADIO ? MFT_RADIOCHECK : 0);
        info.fState = (t->disabled ? MFS_DISABLED : MFS_ENABLED) | (t->checked ? MFS_CHECKED : 0);
        info.wID = (UINT)(t - tray.items) + 1;
        info.hSubMenu = deeper;
        info.dwTypeData = t->label;
        InsertMenuItemW(menu, (UINT)-1, TRUE, &info);
    }
    return menu;
}

static void open_menu(int x, int y) {
    static bool open;
    int ids[256]; // the app may change the menu while it is open
    size_t at = 0, count = MIN(tray.count, COUNT(ids));
    if (open || !count) return;
    for (size_t i = 0; i < count; i++)
        ids[i] = tray.items[i].id;
    HMENU menu = build_menu(&at, 0);
    open = true;
    SetForegroundWindow(desktop.helper); // or the menu would stay when one clicks somewhere else
    UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    size_t chosen = (size_t)TrackPopupMenuEx(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | side, x, y, desktop.helper, NULL);
    open = false;
    PostMessageW(desktop.helper, WM_NULL, 0,
                 0); // and this makes it close the first time, as Microsoft advises
    DestroyMenu(menu);
    if (chosen && chosen <= count) push_event((Event){.kind = EV_TRAY_MENU, .id = ids[chosen - 1]});
}

bool tray_message(UINT message, WPARAM w, LPARAM l) {
    static UINT taskbar_created;
    if (!taskbar_created) taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    if (message == taskbar_created) { // the taskbar crashed and came back, or only starts now
        tray.added = false;
        if (tray.wanted) put_icon();
        return true;
    }
    if (message != WM_TRAY) return false;
    switch (LOWORD(l)) {
    case NIN_SELECT:
    case NIN_KEYSELECT: push_event((Event){.kind = EV_TRAY_CLICK}); break;
    case WM_CONTEXTMENU: open_menu(GET_X_LPARAM(w), GET_Y_LPARAM(w)); break;
    case NIN_BALLOONUSERCLICK:
        push_event((Event){.kind = EV_TRAY_CLICK});
        __attribute__((fallthrough));
    case NIN_BALLOONHIDE:
    case NIN_BALLOONTIMEOUT:
        if (!tray.wanted) remove_icon();
        break;
    default: break;
    }
    return true;
}

// ---- notifications

typedef struct {
    const wchar_t *title, *text;
    bool shown;
} NotifyJob;

static void notify_job(void *arg) {
    NotifyJob *j = arg;
    if (!tray.added && !put_icon()) return;
    NOTIFYICONDATAW data = icon_data(NIF_INFO);
    lstrcpynW(data.szInfoTitle, j->title, COUNT(data.szInfoTitle));
    lstrcpynW(data.szInfo, *j->text ? j->text : L" ",
              COUNT(data.szInfo)); // an empty text would take the notification away
    data.dwInfoFlags = NIIF_USER | NIIF_RESPECT_QUIET_TIME;
    j->shown = Shell_NotifyIconW(NIM_MODIFY, &data);
}
bool notify(const char *title, const char *text) {
    Arena a = {0};
    NotifyJob j = {.title = utf16(&a, title), .text = utf16(&a, text)};
    run_on_window_thread(notify_job, &j);
    arena_release(&a);
    return j.shown;
}
