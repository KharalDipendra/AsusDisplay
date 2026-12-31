// What the tray icon shows and offers. The main loop owns the menu.
#pragma once
#include "app.h"
#include "desktop/tray.h"

// Ready to use when all zero.
typedef struct {
    TrayItem *items;
    size_t count, room;
    // A hash of what the system shows.
    u64 shown;
    const u32 *icon;
    Arena arena, icon_arena;
} TrayMenu;

// Brings the icon up to date. Does nothing when it would look the same.
void tray_menu_update(TrayMenu *menu, const App *a);
void tray_menu_release(TrayMenu *menu);
// At EV_TRAY_MENU. The id says all by itself, so it does not matter that the menu may have changed
// since the person opened it. True when it is the window that should open or close.
bool tray_menu_chosen(App *a, int id);
// At EV_TRAY_SCROLL.
void tray_menu_scrolled(App *a, int direction);
