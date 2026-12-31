// Global shortcuts and the on-screen menu keys.
#include "pages.h"
#include "base/text.h"

static const char *const keys[] = {
    "Up", "Down", "Left", "Right",  "0",        "1",     "2",   "3",     "4",
    "A",  "B",    "C",    "E",      "F",        "H",     "K",   "M",     "O",
    "P",  "S",    "U",    "PageUp", "PageDown", "Space", "Tab", "Enter",
};

static void general_card(Ui *ui, App *a) {
    Hotkeys *h = &a->hotkeys;
#ifdef _WIN32
    const char *about =
        "Trigger monitor actions and OSD navigation from anywhere using global keyboard shortcuts.";
#else
    const char *about =
        "Works natively on X11; on Wayland bind `asusdisplay` CLI commands in your compositor.";
#endif
    bool changed = false;
    ui_card(ui, "HotKeys & EZ OSD");
    changed |= ui_switch_row(ui, "hk-enabled", "Enable global hotkeys", hint(about), &h->enabled,
                             false);
    changed |= ui_switch_row(ui, "hk-cursor", "Target monitor under mouse cursor",
                             hint("Controls whichever monitor your mouse cursor is currently on."),
                             &h->target_under_cursor, !h->enabled);
    changed |= ui_switch_row(
        ui, "hk-ez-nav", "EZ OSD keyboard navigation",
        hint(
            "When OSD is opened with the EZ OSD hotkey, Ctrl + Arrows / Enter / Backspace drives the menu."),
        &h->ez_osd_nav, !h->enabled);
    changed |= ui_switch_row(
        ui, "hk-gamepad", "Gamepad EZ OSD control",
        hint("Press LB+RB+LT+RT on a controller, START to open OSD, and D-pad/A/B to navigate."),
        &h->gamepad_osd, false);
    if (ui_button_row(ui, "hk-reset", "Reset keybindings",
                      hint("Restores all shortcut combinations to their factory defaults."),
                      "Reset Defaults", BUTTON_NORMAL, false))
        app_hotkeys_reset(a);
    ui_end(ui);
    if (changed) app_hotkeys_changed(a);
}

static bool flip_button(Ui *ui, const char *id, const char *label, bool *on, bool disabled) {
    if (!ui_button(ui, id, label, *on ? BUTTON_PRIMARY : BUTTON_NORMAL, disabled)) return false;
    *on = !*on;
    return true;
}

// True when something about it was changed.
static bool binding_row(Ui *ui, const Hotkeys *h, HotkeyBinding *b) {
    char combo[48], key[16];
    KeyCombo *c = &b->combo;
    combo_label(c, combo);
    key_normalize(c->key, key);
    int taken = b->enabled ? hotkeys_conflict(h, b->action, c) : -1;
    ui_row(ui, hotkey_label(b->action),
           taken >= 0
               ? hint_error(ui_fmt(ui, "Conflicts with %s", hotkey_label((HotkeyAction)taken)))
               : hint(combo));
    ui_hbox_wrap(ui, 6);
    bool off = !h->enabled, changed = false;
    changed |= flip_button(ui, "ctrl", "Ctrl", &c->ctrl, off);
    changed |= flip_button(ui, "alt", "Alt", &c->alt, off);
    changed |= flip_button(ui, "shift", "Shift", &c->shift, off);
    Option options[COUNT(keys)];
    int chosen = -1;
    for (int i = 0; i < (int)COUNT(keys); i++) {
        options[i] = (Option){i, keys[i]};
        if (str_eq(keys[i], key)) chosen = i;
    }
    if (ui_dropdown_sized(ui, "key", 96, OPTIONS(options), &chosen, "Key", off)) {
        copy_text(c->key, sizeof c->key, keys[chosen]);
        changed = true;
    }
    changed |= ui_switch(ui, "on", &b->enabled, off);
    ui_end(ui);
    ui_end(ui);
    return changed;
}

void hotkeys_page(Ui *ui, App *a) {
    general_card(ui, a);
    bool changed = false;
    ui_dim(ui, !a->hotkeys.enabled);
    ui_card(ui, "Action Bindings");
    for (int i = 0; i < HK_COUNT; i++) {
        ui_push_index(ui, i);
        changed |= binding_row(ui, &a->hotkeys, &a->hotkeys.bindings[i]);
        ui_pop_index(ui);
    }
    ui_end(ui);
    ui_end(ui);
    if (changed) app_hotkeys_changed(a);
}
