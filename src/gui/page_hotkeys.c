// Global shortcuts and the on-screen menu keys.
#include "pages.h"

static const char *const keys[] = {
    "Up", "Down", "Left", "Right", "0", "1", "2", "3", "4", "A", "B", "C", "E", "F", "H", "K", "M", "O", "P", "S", "U", "PageUp", "PageDown",
    "Space", "Tab", "Enter",
};

static void general_card(App *a) {
    Hotkeys *h = &a->hotkeys;
#ifdef _WIN32
    const char *about = "Trigger monitor actions and OSD navigation from anywhere using global keyboard shortcuts.";
#else
    const char *about = "Works natively on X11; on Wayland bind `asusdisplay` CLI commands in your compositor.";
#endif
    bool changed = false;
    ui_card("HotKeys & EZ OSD");
    if (ui_switch_row("hk-enabled", "Enable global hotkeys", hint(about), h->enabled, false)) {
        h->enabled = !h->enabled;
        changed = true;
    }
    if (ui_switch_row("hk-cursor", "Target monitor under mouse cursor", hint("Controls whichever monitor your mouse cursor is currently on."),
                      h->target_under_cursor, !h->enabled)) {
        h->target_under_cursor = !h->target_under_cursor;
        changed = true;
    }
    if (ui_switch_row("hk-ez-nav", "EZ OSD keyboard navigation",
                      hint("When OSD is opened with the EZ OSD hotkey, Ctrl + Arrows / Enter / Backspace drives the menu."),
                      h->ez_osd_nav, !h->enabled)) {
        h->ez_osd_nav = !h->ez_osd_nav;
        changed = true;
    }
    if (ui_switch_row("hk-gamepad", "Gamepad EZ OSD control",
                      hint("Press LB+RB+LT+RT on a controller, START to open OSD, and D-pad/A/B to navigate."), h->gamepad_osd, false)) {
        h->gamepad_osd = !h->gamepad_osd;
        changed = true;
    }
    if (ui_button_row("hk-reset", "Reset keybindings", hint("Restores all shortcut combinations to their factory defaults."),
                      "Reset Defaults", BUTTON_NORMAL, false)) app_hotkeys_reset(a);
    ui_end();
    if (changed) app_hotkeys_changed(a);
}

static bool flip(const char *id, const char *label, bool *on, bool disabled) {
    if (!ui_button(id, label, *on ? BUTTON_PRIMARY : BUTTON_NORMAL, disabled)) return false;
    *on = !*on;
    return true;
}

// True when something about it was changed.
static bool binding_row(const Hotkeys *h, HotkeyBinding *b) {
    char combo[48], key[16];
    KeyCombo *c = &b->combo;
    combo_label(c, combo);
    key_normalize(c->key, key);
    int taken = b->enabled ? hotkeys_conflict(h, b->action, c) : -1;
    ui_row(hotkey_label(b->action), taken >= 0 ? hint_error(ui_fmt("Conflicts with %s", hotkey_label((HotkeyAction)taken))) : hint(combo));
    ui_hbox_wrap(6);
    bool off = !h->enabled, changed = false;
    changed |= flip("ctrl", "Ctrl", &c->ctrl, off);
    changed |= flip("alt", "Alt", &c->alt, off);
    changed |= flip("shift", "Shift", &c->shift, off);
    Option options[COUNT(keys)];
    for (size_t i = 0; i < COUNT(keys); i++) options[i] = (Option){keys[i], keys[i]};
    int pick = ui_dropdown("key", options, COUNT(keys), key, off, 96, "Key");
    if (pick >= 0) {
        copy_text(c->key, sizeof c->key, keys[pick]);
        changed = true;
    }
    if (ui_switch("on", b->enabled, off)) {
        b->enabled = !b->enabled;
        changed = true;
    }
    ui_end();
    ui_end();
    return changed;
}

void hotkeys_page(App *a) {
    general_card(a);
    bool changed = false;
    ui_dim(!a->hotkeys.enabled);
    ui_card("Action Bindings");
    for (int i = 0; i < HK_COUNT; i++) {
        ui_push_index(i);
        changed |= binding_row(&a->hotkeys, &a->hotkeys.bindings[i]);
        ui_pop_index();
    }
    ui_end();
    ui_end();
    if (changed) app_hotkeys_changed(a);
}
