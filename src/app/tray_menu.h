// What the tray icon shows and offers.
#pragma once
#include "app.h"

// What is left for the main loop to do.
typedef enum { TRAY_NOTHING, TRAY_TOGGLE_WINDOW } TrayAsk;

// Shows the current state; does nothing when it looks the same as before.
void tray_update(const App *a);
// At EV_TRAY_MENU.
TrayAsk tray_menu_chosen(App *a, int id);
// At EV_TRAY_SCROLL.
void tray_scrolled(App *a, int direction);
void tray_release(void);
