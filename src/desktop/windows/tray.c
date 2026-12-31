// The icon in the notification area.
#include "windows_desktop.h"
#include "base/memory.h"
#include "base/text.h"
#include "base/utf16.h"
#include <shellapi.h>
#include <stdlib.h>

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

// Most calls only change the menu or the tooltip.
static void set_picture(Tray *tray, const u32 *argb, int size) {
    size_t bytes = (size_t)size * (size_t)size * sizeof *argb;
    if (tray->icon && size == tray->picture_size && !memcmp(argb, tray->picture, bytes)) return;
    HICON old = tray->icon;
    tray->icon = icon_from_picture(argb, size, size,
                                   GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()));
    if (old) DestroyIcon(old);
    free(tray->picture);
    tray->picture = new_memory(bytes);
    memcpy(tray->picture, argb, bytes);
    tray->picture_size = size;
}

static void show_job(void *job) {
    ShowJob *j = job;
    Tray *tray = &desktop.tray;
    arena_reset(&tray->arena);
    keep_items(tray, j->items, j->count);
    lstrcpynW(tray->tooltip, utf16(&tray->arena, j->tooltip), COUNT(tray->tooltip));
    set_picture(tray, j->argb, j->size);
    tray->wanted = true;
    j->shown = put_icon(tray);
}

bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count) {
    ShowJob j = {.argb = argb, .size = size, .tooltip = text.text, .items = items, .count = count};
    run_on_window_thread(show_job, &j);
    return j.shown;
}

static void is_shown_job(void *shown) {
    *(bool *)shown = desktop.tray.added;
}

bool tray_is_shown(void) {
    bool shown = false;
    run_on_window_thread(is_shown_job, &shown);
    return shown;
}

static void hide_job(void *unused) {
    (void)unused;
    Tray *tray = &desktop.tray;
    remove_icon(tray);
    if (tray->icon) DestroyIcon(tray->icon);
    free(tray->picture);
    arena_release(&tray->arena);
    tray->icon = NULL;
    tray->picture = NULL;
    tray->items = NULL;
    tray->count = 0;
    tray->wanted = false;
}

void tray_hide(void) {
    run_on_window_thread(hide_job, NULL);
}

// ---- what the taskbar says

static void taskbar_is_new(Tray *tray) {
    tray->added = false;
    if (tray->wanted) put_icon(tray);
}

static void icon_message(const MSG *m) {
    switch (LOWORD(m->lParam)) {
    case NIN_SELECT:
    case NIN_KEYSELECT: push_event((DesktopEvent){.kind = EV_TRAY_CLICK}); break;
    case WM_CONTEXTMENU: tray_open_menu(GET_X_LPARAM(m->wParam), GET_Y_LPARAM(m->wParam)); break;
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
