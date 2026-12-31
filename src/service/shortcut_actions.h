// What each keyboard shortcut does to a monitor, and the monitor's own menu, which a gamepad and
// the dial work as well.
#pragma once
#include "desk.h"

typedef struct {
    // The monitor whose menu the program opened, or NO_MONITOR. It does not notice when the person
    // closes the menu with the monitor's buttons.
    MonitorHandle menu_is_open_on;
    // The picture-in-picture layout to go back to. 0 when none was seen yet.
    u16 last_pip_layout;
} ShortcutActions;

// Says nothing when the monitor does not have what the shortcut is about.
void shortcut_carry_out(ShortcutActions *s, Desk *d, ShortcutId id, MonitorHandle monitor);
// To be called before a change from elsewhere, which may choose or end a picture-in-picture
// layout.
void shortcut_notice_edit(ShortcutActions *s, Desk *d, MonitorHandle monitor, Edit edit);

// ---- the monitor's own menu

// Presses a key in the menu that is open, or on the monitor on screen when none is.
void menu_press(ShortcutActions *s, Desk *d, MenuKey key);
// Closes the menu that is open, or opens that of the monitor on screen.
void menu_toggle(ShortcutActions *s, Desk *d);
// The menu goes with its monitor. To be called after monitors may have gone.
void menu_check_monitor(ShortcutActions *s, const Desk *d);
