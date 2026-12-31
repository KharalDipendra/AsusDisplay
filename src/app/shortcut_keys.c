#include "shortcut_keys.h"
#include "base/text.h"
#include "desktop/shortcuts.h"

// The ids by which the system tells the shortcuts apart.
enum { FIRST_SHORTCUT_ID = 100, FIRST_MENU_ID = 1000 };

static const struct {
    int key;
    MenuKey menu_key;
} MENU_KEYS[] = {
    {KEY_UP, MENU_UP},       {KEY_DOWN, MENU_DOWN},   {KEY_LEFT, MENU_LEFT},
    {KEY_RIGHT, MENU_RIGHT}, {KEY_ENTER, MENU_ENTER}, {KEY_BACKSPACE, MENU_BACK},
};

// Without Ctrl, Alt or Shift the key could not be typed any more in any program.
static u8 mods_of(const KeyCombo *keys) {
    u8 mods = 0;
    if (keys->ctrl) mods |= MOD_CTRL;
    if (keys->alt) mods |= MOD_ALT;
    if (keys->shift) mods |= MOD_SHIFT;
    return mods;
}

// Moves a value up or down, so it does no harm when it comes again. The others would switch back
// and forth while they are held.
static bool is_step(ShortcutId id) {
    switch (id) {
    case SHORTCUT_BRIGHTNESS_UP:
    case SHORTCUT_BRIGHTNESS_DOWN:
    case SHORTCUT_CONTRAST_UP:
    case SHORTCUT_CONTRAST_DOWN:
    case SHORTCUT_SATURATION_UP:
    case SHORTCUT_SATURATION_DOWN:
    case SHORTCUT_OVERDRIVE_UP:
    case SHORTCUT_OVERDRIVE_DOWN:
    case SHORTCUT_BLUE_LIGHT_UP:
    case SHORTCUT_BLUE_LIGHT_DOWN:
    case SHORTCUT_SHADOW_BOOST_UP:
    case SHORTCUT_SHADOW_BOOST_DOWN: return true;
    default: return false;
    }
}

// ---- taking and giving back

static void give_back_shortcuts(ShortcutKeys *k) {
    for (int i = 0; i < SHORTCUT_COUNT; i++) {
        if (k->is_taken[i]) shortcut_unregister(FIRST_SHORTCUT_ID + i);
        k->is_taken[i] = false;
    }
}

static void take_or_give_back_menu_keys(ShortcutKeys *k) {
    bool are_needed = k->is_menu_open && k->wanted.enabled && k->wanted.menu_keys;
    if (are_needed == k->has_menu_keys) return;
    k->has_menu_keys = are_needed;
    for (int i = 0; i < (int)COUNT(MENU_KEYS); i++) {
        if (are_needed)
            shortcut_register(FIRST_MENU_ID + i, MOD_CTRL | SHORTCUT_REPEATS, MENU_KEYS[i].key,
                              NULL);
        else
            shortcut_unregister(FIRST_MENU_ID + i);
    }
}

void shortcut_keys_follow_menu(ShortcutKeys *k, bool is_open) {
    k->is_menu_open = is_open;
    take_or_give_back_menu_keys(k);
}

void shortcut_keys_take(ShortcutKeys *k, const Shortcuts *wanted) {
    k->wanted = *wanted;
    give_back_shortcuts(k);
    take_or_give_back_menu_keys(k);
    if (!wanted->enabled) return;
    for (int i = 0; i < SHORTCUT_COUNT; i++) {
        const Shortcut *s = &wanted->at[i];
        KeyCode key = key_by_name(s->keys.key);
        u8 mods = mods_of(&s->keys), once = is_step(s->id) ? 0 : SHORTCUT_ONCE;
        if (!s->enabled || !mods || key == KEY_NONE) continue;
        // Another program may have the keys. The other shortcuts work all the same, so nothing is
        // said about it.
        k->is_taken[i] = shortcut_register(FIRST_SHORTCUT_ID + i, mods | once, key, NULL);
    }
}

void shortcut_keys_release(ShortcutKeys *k) {
    give_back_shortcuts(k);
    shortcut_keys_follow_menu(k, false);
}

// ---- when they are pressed

void shortcut_keys_pressed(const ShortcutKeys *k, int id, MonitorHandle active) {
    int menu_key = id - FIRST_MENU_ID, place = id - FIRST_SHORTCUT_ID;
    if (menu_key >= 0 && menu_key < (int)COUNT(MENU_KEYS))
        request_send((Request){.kind = REQUEST_MENU_KEY, .menu_key = MENU_KEYS[menu_key].menu_key});
    else if (place >= 0 && place < SHORTCUT_COUNT && k->is_taken[place])
        request_send((Request){
            .kind = REQUEST_SHORTCUT,
            .monitor = active,
            .shortcut = {.id = k->wanted.at[place].id, .under_mouse = k->wanted.under_mouse}});
}
