// Which keys the app takes system-wide, and what they mean when they are pressed.
//
// After the shortcut for the monitor's own menu, Ctrl with the arrow keys, Enter and Backspace
// moves in that menu, until the shortcut is pressed again. Those keys are taken only in between,
// since other programs use them too.
#include "base/text.h"
#include "desktop/window.h"
#include "service/worker.h"

enum { FIRST_BINDING_ID = 100, FIRST_MENU_ID = 1000 };

static const struct {
    int key;
    u16 op;
} MENU_KEYS[] = {
    {KEY_UP, OSD_UP},       {KEY_DOWN, OSD_DOWN},    {KEY_LEFT, OSD_LEFT},
    {KEY_RIGHT, OSD_RIGHT}, {KEY_ENTER, OSD_SELECT}, {KEY_BACKSPACE, OSD_BACK},
};

static bool registered[HK_COUNT];
static bool menu_keys_on;

static int key_code(const char *name) {
    static const struct {
        const char *name;
        int key;
    } NAMES[] = {
        {"Up", KEY_UP},          {"Down", KEY_DOWN},
        {"Left", KEY_LEFT},      {"Right", KEY_RIGHT},
        {"PageUp", KEY_PAGE_UP}, {"PageDown", KEY_PAGE_DOWN},
        {"Enter", KEY_ENTER},    {"Backspace", KEY_BACKSPACE},
        {"Space", KEY_SPACE},    {"Tab", KEY_TAB},
        {"F1", KEY_F1},          {"F2", KEY_F2},
        {"F3", KEY_F3},          {"F4", KEY_F4},
        {"F5", KEY_F5},          {"F6", KEY_F6},
        {"F7", KEY_F7},          {"F8", KEY_F8},
        {"F9", KEY_F9},          {"F10", KEY_F10},
        {"F11", KEY_F11},        {"F12", KEY_F12},
    };
    char clean[16];
    key_normalize(name, clean);
    bool letter = clean[0] >= 'A' && clean[0] <= 'Z';
    if (clean[0] && !clean[1] && (letter || is_digit((u8)clean[0]))) return clean[0];
    for (size_t i = 0; i < COUNT(NAMES); i++)
        if (str_eq(clean, NAMES[i].name)) return NAMES[i].key;
    return KEY_NONE;
}

bool shortcut_key(const KeyCombo *c, u8 *mods, int *key) {
    *mods = (u8)((c->ctrl ? MOD_CTRL : 0) | (c->alt ? MOD_ALT : 0) | (c->shift ? MOD_SHIFT : 0));
    *key = key_code(c->key);
    return *mods && *key != KEY_NONE;
}

static void take_menu_keys(bool on) {
    if (on == menu_keys_on) return;
    menu_keys_on = on;
    for (size_t i = 0; i < COUNT(MENU_KEYS); i++) {
        int id = FIRST_MENU_ID + (int)i;
        if (on)
            hotkey_register(id, MOD_CTRL | SHORTCUT_REPEATS, MENU_KEYS[i].key, NULL);
        else
            hotkey_unregister(id);
    }
}

static void release_bindings(void) {
    for (int i = 0; i < HK_COUNT; i++) {
        if (registered[i]) hotkey_unregister(FIRST_BINDING_ID + i);
        registered[i] = false;
    }
}

void shortcuts_apply(const Hotkeys *h) {
    release_bindings();
    if (!h->enabled || !h->ez_osd_nav) take_menu_keys(false);
    if (!h->enabled) return;
    for (int i = 0; i < HK_COUNT; i++) {
        u8 mods;
        int key;
        const HotkeyBinding *b = &h->bindings[i];
        // Another program may have the keys already. The rest still works, so nothing is said about
        // it.
        if (!b->enabled || !shortcut_key(&b->combo, &mods, &key)) continue;
        registered[i] = hotkey_register(FIRST_BINDING_ID + i, mods, key, NULL);
    }
}

void shortcuts_stop(void) {
    release_bindings();
    take_menu_keys(false);
}

Shortcut shortcut_pressed(const Hotkeys *h, int id) {
    int menu_key = id - FIRST_MENU_ID, binding = id - FIRST_BINDING_ID;
    if (menu_key >= 0 && menu_key < (int)COUNT(MENU_KEYS))
        return (Shortcut){.kind = SHORTCUT_OSD_KEY, .op = MENU_KEYS[menu_key].op};
    if (binding < 0 || binding >= HK_COUNT || !registered[binding])
        return (Shortcut){.kind = SHORTCUT_NONE};
    HotkeyAction action = h->bindings[binding].action;
    if (action == HK_EZ_OSD_TOGGLE && h->ez_osd_nav) take_menu_keys(!menu_keys_on);
    return (Shortcut){.kind = SHORTCUT_ACTION, .action = action};
}
