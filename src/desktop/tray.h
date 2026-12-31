// The tray icon: its picture, its tooltip and what its menu offers.
#pragma once
#include "app/app.h"

u32 *app_icon(Arena *a, int size);                          // size * size pixels, 0xAARRGGBB, not premultiplied

typedef enum { TRAY_NOTHING, TRAY_TOGGLE_WINDOW } TrayAsk;  // what is left for the main loop to do

void tray_update(const App *a);                             // shows the current state; does nothing when it looks the same as before
TrayAsk tray_menu_chosen(App *a, int id);                   // EV_TRAY_MENU
void tray_scrolled(App *a, int direction);                  // EV_TRAY_SCROLL
void tray_release(void);
