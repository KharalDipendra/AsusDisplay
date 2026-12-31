// The tray icon and desktop notifications.
#pragma once
#include "base/arena.h"

// The app's icon: size * size pixels, 0xAARRGGBB, not premultiplied.
u32 *app_icon(Arena *a, int size);

// How an item that can be checked looks.
typedef enum { MARK_NONE, MARK_CHECK, MARK_RADIO } TrayMark;
// A menu is a flat list: an item followed by deeper ones is a submenu.
typedef struct {
    int id;
    const char *label;
    bool checked, separator, disabled;
    u8 depth, mark;
} TrayItem;
// The icon's name, then the tooltip's first line and the rest. Windows shows only the rest.
typedef struct {
    const char *title, *heading, *text;
} TrayText;

// Call it again to change the icon. False when there is no tray.
bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count);
void tray_hide(void);
bool notify(const char *title, const char *text);
