// The icon in the notification area, and notifications. A notification hangs on an icon there, so
// without a tray icon one is added for as long as the notification lasts.
#include "windows_desktop.h"
#include "base/buf.h"
#include "base/text.h"
#include "base/utf16.h"
#include <shellapi.h>

enum { WM_TRAY = WM_APP + 100, ICON_ID = 1 };

// ---- the icon

static NOTIFYICONDATAW icon_data(UINT flags) {
    HICON icon = desktop.tray.icon;
    return (NOTIFYICONDATAW){.cbSize = sizeof(NOTIFYICONDATAW),
                             .hWnd = desktop.window_thread.helper,
                             .uID = ICON_ID,
                             .uFlags = flags,
                             .uCallbackMessage = WM_TRAY,
                             .hIcon = icon ? icon : LoadIconW(desktop.program, PROGRAM_ICON),
                             .uVersion = NOTIFYICON_VERSION_4};
}

static bool put_icon(Tray *tray) {
    NOTIFYICONDATAW data = icon_data(NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP);
    wcscpy(data.szTip, tray->tooltip);
    if (tray->added && Shell_NotifyIconW(NIM_MODIFY, &data)) return true;
    // A busy taskbar can add the icon and still answer too late, which counts as a failure. Then it
    // has one to change.
    tray->added = Shell_NotifyIconW(NIM_ADD, &data) || Shell_NotifyIconW(NIM_MODIFY, &data);
    if (tray->added) Shell_NotifyIconW(NIM_SETVERSION, &data);
    return tray->added;
}

static void remove_icon(Tray *tray) {
    NOTIFYICONDATAW data = icon_data(0);
    if (tray->added) Shell_NotifyIconW(NIM_DELETE, &data);
    tray->added = false;
}

// ---- showing and hiding it

typedef struct {
    const u32 *argb;
    int size;
    const char *tooltip;
    const TrayItem *items;
    size_t count;
    bool shown;
} ShowJob;

static void keep_items(Tray *tray, const TrayItem *items, size_t count) {
    tray->count = count;
    tray->items = NEW_ARRAY(&tray->arena, TrayItem, count);
    for (size_t i = 0; i < count; i++) {
        tray->items[i] = items[i];
        tray->items[i].label = str_dup(&tray->arena, items[i].label ? items[i].label : "");
    }
}

static void show_job(void *job) {
    ShowJob *j = job;
    Tray *tray = &desktop.tray;
    HICON old = tray->icon;
    arena_reset(&tray->arena);
    keep_items(tray, j->items, j->count);
    lstrcpynW(tray->tooltip, utf16(&tray->arena, j->tooltip), COUNT(tray->tooltip));
    tray->icon = icon_from_picture(j->argb, j->size, j->size,
                                   GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()));
    tray->wanted = true;
    j->shown = put_icon(tray);
    if (old) DestroyIcon(old);
}

bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count) {
    ShowJob j = {.argb = argb, .size = size, .tooltip = text.text, .items = items, .count = count};
    run_on_window_thread(show_job, &j);
    return j.shown;
}

static void hide_job(void *unused) {
    (void)unused;
    Tray *tray = &desktop.tray;
    remove_icon(tray);
    if (tray->icon) DestroyIcon(tray->icon);
    arena_release(&tray->arena);
    tray->icon = NULL;
    tray->items = NULL;
    tray->count = 0;
    tray->wanted = false;
}

void tray_hide(void) {
    run_on_window_thread(hide_job, NULL);
}

// ---- notifications

typedef struct {
    const wchar_t *title, *text;
    bool shown;
} NotifyJob;

static void notify_job(void *job) {
    NotifyJob *j = job;
    if (!desktop.tray.added && !put_icon(&desktop.tray)) return;
    // An empty text would take the notification away.
    const wchar_t *text = *j->text ? j->text : L" ";
    NOTIFYICONDATAW data = icon_data(NIF_INFO);
    lstrcpynW(data.szInfoTitle, j->title, COUNT(data.szInfoTitle));
    lstrcpynW(data.szInfo, text, COUNT(data.szInfo));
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

// ---- what the taskbar says

static void taskbar_is_new(Tray *tray) {
    tray->added = false;
    if (tray->wanted) put_icon(tray);
}

static void notification_gone(Tray *tray) {
    if (!tray->wanted) remove_icon(tray);
}

static void icon_message(const MSG *m) {
    switch (LOWORD(m->lParam)) {
    case NIN_SELECT:
    case NIN_KEYSELECT: push_event((DesktopEvent){.kind = EV_TRAY_CLICK}); break;
    case WM_CONTEXTMENU: tray_open_menu(GET_X_LPARAM(m->wParam), GET_Y_LPARAM(m->wParam)); break;
    case NIN_BALLOONUSERCLICK:
        push_event((DesktopEvent){.kind = EV_TRAY_CLICK});
        notification_gone(&desktop.tray);
        break;
    case NIN_BALLOONHIDE:
    case NIN_BALLOONTIMEOUT: notification_gone(&desktop.tray); break;
    default: break;
    }
}

void tray_start(void) {
    desktop.tray.taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
}

bool tray_message(const MSG *m) {
    // It crashed and came back, or only starts now.
    bool taskbar_created = m->message == desktop.tray.taskbar_created;
    if (taskbar_created) taskbar_is_new(&desktop.tray);
    if (m->message == WM_TRAY) icon_message(m);
    return taskbar_created || m->message == WM_TRAY;
}
