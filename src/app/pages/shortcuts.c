// The HotKeys page: the shortcuts that work everywhere, and their keys.
#include "pages.h"
#include "this_system.h"
#include "base/keys.h"
#include "base/text.h"

// The keys to choose from.
static const KeyCode KEYS[] = {
    KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT,   '0',           '1',       '2',     '3',       '4',
    'A',    'B',      'C',      'E',         'F',           'H',       'K',     'M',       'O',
    'P',    'S',      'U',      KEY_PAGE_UP, KEY_PAGE_DOWN, KEY_SPACE, KEY_TAB, KEY_ENTER,
};

static void general_card(Ui *ui, App *a) {
    Shortcuts new = a->shortcuts.wanted;
    bool changed = false;
    ui_card(ui, "HotKeys & EZ OSD");
    changed |= ui_switch_row(ui, "hk-enabled", "Enable global hotkeys", hint(THIS_SYSTEM.shortcuts),
                             &new.enabled, false);
    changed |= ui_switch_row(ui, "hk-cursor", "Target monitor under mouse cursor",
                             hint("Controls whichever monitor your mouse cursor is currently on."),
                             &new.under_mouse, !new.enabled);
    changed |= ui_switch_row(ui, "hk-ez-nav", "EZ OSD keyboard navigation",
                             hint("When OSD is opened with the EZ OSD hotkey, Ctrl + Arrows / "
                                  "Enter / Backspace drives the menu."),
                             &new.menu_keys, !new.enabled);
    changed |= ui_switch_row(ui, "hk-gamepad", "Gamepad EZ OSD control",
                             hint("Press LB+RB+LT+RT on a controller, START to open OSD, and "
                                  "D-pad/A/B to navigate."),
                             &new.menu_gamepad, false);
    bool reset = ui_button_row(ui, "hk-reset", "Reset keybindings",
                               hint("Restores all shortcut combinations to their factory "
                                    "defaults."),
                               "Reset Defaults", BUTTON_NORMAL, false);
    ui_end(ui);
    if (reset)
        app_reset_shortcuts(a);
    else if (changed)
        app_set_shortcuts(a, &new);
}

// ---- the keys of one shortcut

static bool flip_button(Ui *ui, const char *id, const char *label, bool *on, bool disabled) {
    if (!ui_button(ui, id, label, *on ? BUTTON_PRIMARY : BUTTON_NORMAL, disabled)) return false;
    *on = !*on;
    return true;
}

static bool key_dropdown(Ui *ui, KeyCombo *keys, bool disabled) {
    Option options[COUNT(KEYS)];
    KeyCode key = key_by_name(keys->key);
    int chosen = -1;
    for (int i = 0; i < (int)COUNT(KEYS); i++) {
        options[i] = (Option){i, key_name(KEYS[i])};
        if (KEYS[i] == key) chosen = i;
    }
    if (!ui_dropdown_sized(ui, "key", 96, OPTIONS(options), &chosen, "Key", disabled)) return false;
    copy_text(keys->key, sizeof keys->key, key_name(KEYS[chosen]));
    return true;
}

static Hint keys_hint(Ui *ui, const Shortcuts *all, const Shortcut *s) {
    ShortcutId taken = s->enabled ? shortcuts_conflict(all, s->id, &s->keys) : SHORTCUT_COUNT;
    if (taken != SHORTCUT_COUNT)
        return hint_error(ui_fmt(ui, "Conflicts with %s", shortcut_label(taken)));
    char keys[48];
    key_combo_label(&s->keys, keys);
    return hint(ui_fmt(ui, "%s", keys));
}

// True when something about it was changed.
static bool shortcut_row(Ui *ui, const Shortcuts *all, Shortcut *s) {
    bool disabled = !all->enabled, changed = false;
    ui_row(ui, shortcut_label(s->id), keys_hint(ui, all, s));
    ui_hbox_wrap(ui, 6);
    changed |= flip_button(ui, "ctrl", "Ctrl", &s->keys.ctrl, disabled);
    changed |= flip_button(ui, "alt", "Alt", &s->keys.alt, disabled);
    changed |= flip_button(ui, "shift", "Shift", &s->keys.shift, disabled);
    changed |= key_dropdown(ui, &s->keys, disabled);
    changed |= ui_switch(ui, "on", &s->enabled, disabled);
    ui_end(ui);
    ui_end(ui);
    return changed;
}

static void keys_card(Ui *ui, App *a) {
    Shortcuts new = a->shortcuts.wanted;
    bool changed = false;
    ui_dim(ui, !new.enabled);
    ui_card(ui, "Action Bindings");
    for (int i = 0; i < SHORTCUT_COUNT; i++) {
        ui_push_index(ui, i);
        changed |= shortcut_row(ui, &new, &new.at[i]);
        ui_pop_index(ui);
    }
    ui_end(ui);
    ui_end(ui);
    if (changed) app_set_shortcuts(a, &new);
}

void shortcuts_page(Ui *ui, App *a) {
    general_card(ui, a);
    keys_card(ui, a);
}
