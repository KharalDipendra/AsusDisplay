// The shortcuts that work everywhere: which keys the person wants for them, taking these from the
// system, and what they mean when they are pressed.
#pragma once
#include "saved/shortcuts.h"
#include "service/channel.h"

typedef struct {
    Shortcuts wanted;
    // How they were before they were reset, for "Undo".
    Shortcuts before;
    // By place in Shortcuts. Another program may have some of the keys.
    bool is_taken[SHORTCUT_COUNT];
    // As the service told: the shortcut opened a monitor's own menu, and it is not closed yet.
    bool is_menu_open;
    // Ctrl with the arrows, Enter and Backspace: only while that menu is open, since other programs
    // use them too.
    bool has_menu_keys;
} ShortcutKeys;

// Takes the keys of `wanted` and gives back the ones from before.
void shortcut_keys_take(ShortcutKeys *k, const Shortcuts *wanted);
void shortcut_keys_release(ShortcutKeys *k);
// At EVENT_MENU_KEYS.
void shortcut_keys_follow_menu(ShortcutKeys *k, bool is_open);
// At EV_SHORTCUT: `id` is the system's number for the keys. `active` is the monitor they are about.
void shortcut_keys_pressed(const ShortcutKeys *k, int id, MonitorHandle active);
