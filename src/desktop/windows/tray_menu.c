// The menu of the tray icon. It is built each time it opens, from the items the app gave last.
#include "windows_desktop.h"
#include "base/text.h"
#include "base/utf16.h"

// "&" would underline the next letter, "&&" shows one.
static wchar_t *menu_label(Arena *a, const char *text) {
    return utf16(a, str_replace(a, text, "&", "&&"));
}

static void add_item(HMENU menu, const TrayItem *item, UINT number, HMENU submenu, Arena *a) {
    MENUITEMINFOW info = {.cbSize = sizeof info,
                          .fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_DATA,
                          .wID = number,
                          .dwItemData = (ULONG_PTR)item->id};
    if (item->separator) {
        info.fType = MFT_SEPARATOR;
    } else {
        info.fMask |= MIIM_STRING;
        info.dwTypeData = menu_label(a, item->label);
    }
    if (item->mark == MARK_RADIO) info.fType |= MFT_RADIOCHECK;
    if (item->disabled) info.fState |= MFS_DISABLED;
    if (item->checked) info.fState |= MFS_CHECKED;
    if (submenu) {
        info.fMask |= MIIM_SUBMENU;
        info.hSubMenu = submenu;
    }
    const UINT at_the_end = (UINT)-1;
    InsertMenuItemW(menu, at_the_end, TRUE, &info);
}

// The items from *at on that are at least `depth` deep. An item's number in the menu is its place
// in the list, from 1.
static HMENU build_menu(const Tray *tray, size_t *at, u8 depth, Arena *a) {
    HMENU menu = CreatePopupMenu();
    while (*at < tray->count && tray->items[*at].depth >= depth) {
        const TrayItem *item = &tray->items[(*at)++];
        bool has_deeper = *at < tray->count && tray->items[*at].depth > depth;
        HMENU submenu = has_deeper ? build_menu(tray, at, (u8)(depth + 1), a) : NULL;
        add_item(menu, item, (UINT)(item - tray->items) + 1, submenu, a);
    }
    return menu;
}

// Returns when the person has chosen, with the item's number, or 0 for none.
static UINT ask_person(HMENU menu, int x, int y) {
    HWND helper = desktop.window_thread.helper;
    UINT side = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
    SetForegroundWindow(helper); // or the menu would stay when one clicks somewhere else
    UINT chosen = (UINT)TrackPopupMenuEx(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | side, x, y, helper, NULL);
    // This makes it close the first time, as Microsoft advises.
    PostMessageW(helper, WM_NULL, 0, 0);
    return chosen;
}

// The app may give new items while the menu is open, so what was chosen is asked of the menu.
static int id_of(HMENU menu, UINT number) {
    MENUITEMINFOW info = {.cbSize = sizeof info, .fMask = MIIM_DATA};
    GetMenuItemInfoW(menu, number, FALSE, &info);
    return (int)info.dwItemData;
}

void tray_open_menu(int x, int y) {
    Tray *tray = &desktop.tray;
    if (tray->menu_open || !tray->count) return;
    Arena a = {0};
    size_t at = 0;
    HMENU menu = build_menu(tray, &at, 0, &a);
    arena_release(&a);
    tray->menu_open = true;
    UINT chosen = ask_person(menu, x, y);
    tray->menu_open = false;
    if (chosen) push_event((DesktopEvent){.kind = EV_TRAY_MENU, .tray_item = id_of(menu, chosen)});
    DestroyMenu(menu);
}
