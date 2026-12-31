// The tray icon.
#pragma once
#include "base/arena.h"

// The app's icon: size * size pixels, 0xAARRGGBB, not premultiplied.
u32 *app_icon(Arena *a, int size);

// How an item that can be checked looks.
typedef enum { MARK_NONE, MARK_CHECK, MARK_RADIO } TrayMark;
// A menu is a flat list: an item followed by deeper ones is a submenu.
typedef struct {
    // What EV_TRAY_MENU brings back. Above 0, and no other item has the same: separators too need
    // one. The system may bring back that of an item from before the last tray_show().
    int id;
    const char *label;
    bool checked, separator, disabled;
    u8 depth, mark;
} TrayItem;
// The icon's name, then the tooltip's first line and the rest. Windows shows only the rest.
typedef struct {
    const char *title, *heading, *text;
} TrayText;

// Call it again to change the icon. False when there is no tray, or as long as none has answered.
bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count);
// Whether the icon is in a tray where the person can reach it. A tray may come and go at any time.
bool tray_is_shown(void);
void tray_hide(void);
