#include "shortcuts.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/keys.h"
#include "base/text.h"
#include <string.h>

static const char FILE_NAME[] = "hotkeys.json";

// All of them come with Ctrl+Alt, and some with Shift too.
// clang-format off
static const struct {
    const char *name, *label, *key;
    bool shift, enabled;
} DEFAULTS[SHORTCUT_COUNT] = {
    [SHORTCUT_MENU_REMOTE]       = {"ez-osd-toggle",       "EZ OSD Menu (Open / Cycle)", "0",        false, true},
    [SHORTCUT_BRIGHTNESS_UP]     = {"brightness-up",       "Brightness +5",              "Up",       false, true},
    [SHORTCUT_BRIGHTNESS_DOWN]   = {"brightness-down",     "Brightness -5",              "Down",     false, true},
    [SHORTCUT_CROSSHAIR]         = {"toggle-crosshair",    "Toggle Crosshair",           "C",        false, true},
    [SHORTCUT_FPS_COUNTER]       = {"cycle-fps-counter",   "Cycle FPS Counter",          "F",        false, true},
    [SHORTCUT_NEXT_INPUT]        = {"cycle-input",         "Cycle Input Source",         "K",        false, true},
    [SHORTCUT_CONTRAST_UP]       = {"contrast-up",         "Contrast +5",                "PageUp",   false, false},
    [SHORTCUT_CONTRAST_DOWN]     = {"contrast-down",       "Contrast -5",                "PageDown", false, false},
    [SHORTCUT_SATURATION_UP]     = {"saturation-up",       "Saturation +5",              "S",        false, false},
    [SHORTCUT_SATURATION_DOWN]   = {"saturation-down",     "Saturation -5",              "S",        true,  false},
    [SHORTCUT_OVERDRIVE_UP]      = {"overdrive-up",        "OverDrive +1",               "O",        false, false},
    [SHORTCUT_OVERDRIVE_DOWN]    = {"overdrive-down",      "OverDrive -1",               "O",        true,  false},
    [SHORTCUT_BLUE_LIGHT_UP]     = {"blue-light-up",       "Blue Light Filter +1",       "B",        false, false},
    [SHORTCUT_BLUE_LIGHT_DOWN]   = {"blue-light-down",     "Blue Light Filter -1",       "B",        true,  false},
    [SHORTCUT_SHADOW_BOOST_UP]   = {"shadow-boost-up",     "Shadow Boost +1",            "H",        false, false},
    [SHORTCUT_SHADOW_BOOST_DOWN] = {"shadow-boost-down",   "Shadow Boost -1",            "H",        true,  false},
    [SHORTCUT_ASCR]              = {"toggle-ascr",         "Toggle ASCR",                "A",        false, false},
    [SHORTCUT_PIP]               = {"toggle-pip-pbp",      "Toggle PIP / PBP",           "P",        false, false},
    [SHORTCUT_KVM]               = {"toggle-kvm",          "Toggle Smart KVM",           "M",        false, false},
    [SHORTCUT_KVM_USB]           = {"switch-kvm-usb",      "Switch KVM USB-B / USB-C",   "U",        false, false},
    [SHORTCUT_POWER_SAVING]      = {"toggle-power-saving", "Toggle Power Saving",        "E",        false, false},
};
// clang-format on

const char *shortcut_label(ShortcutId id) {
    return DEFAULTS[id].label;
}
const char *shortcut_name(ShortcutId id) {
    return DEFAULTS[id].name;
}
// SHORTCUT_COUNT when there is none of this name.
static ShortcutId shortcut_by_name(const char *name) {
    ShortcutId id = 0;
    while (id < SHORTCUT_COUNT && !str_eq(DEFAULTS[id].name, name))
        id++;
    return id;
}

static Shortcut default_shortcut(ShortcutId id) {
    Shortcut s = {
        .id = id,
        .enabled = DEFAULTS[id].enabled,
        .keys = {.ctrl = true, .alt = true, .shift = DEFAULTS[id].shift},
    };
    copy_text(s.keys.key, sizeof s.keys.key, DEFAULTS[id].key);
    return s;
}

Shortcuts shortcuts_defaults(void) {
    Shortcuts s = {.under_mouse = true, .menu_keys = true};
    for (ShortcutId id = 0; id < SHORTCUT_COUNT; id++)
        s.at[id] = default_shortcut(id);
    return s;
}

// ---- keys

// A key that we don't know keeps its name, in lower case.
void key_normalize(const char *key, char out[16]) {
    enum { CAP = 16 };
    KeyCode known = key_by_name(key);
    if (known != KEY_NONE) {
        copy_text(out, CAP, key_name(known));
        return;
    }
    while (is_space((u8)*key))
        key++;
    copy_text(out, CAP, key);
    size_t len = strlen(out);
    while (len && is_space((u8)out[len - 1]))
        len--;
    out[len] = 0;
    for (char *c = out; *c; c++)
        *c = (char)to_lower(*c);
}

void key_combo_label(const KeyCombo *keys, char out[48]) {
    if (!*keys->key) {
        strcpy(out, "Unassigned");
        return;
    }
    *out = 0;
    if (keys->ctrl) strcat(out, "Ctrl+");
    if (keys->alt) strcat(out, "Alt+");
    if (keys->shift) strcat(out, "Shift+");
    strcat(out, keys->key);
}

static bool has_modifier(const KeyCombo *keys) {
    return keys->ctrl || keys->alt || keys->shift;
}

static bool is_same_combo(const KeyCombo *a, const KeyCombo *b) {
    char key_a[16], key_b[16];
    if (a->ctrl != b->ctrl || a->alt != b->alt || a->shift != b->shift) return false;
    key_normalize(a->key, key_a);
    key_normalize(b->key, key_b);
    return *key_a && str_eq(key_a, key_b);
}

ShortcutId shortcuts_conflict(const Shortcuts *s, ShortcutId id, const KeyCombo *keys) {
    if (!has_modifier(keys)) return SHORTCUT_COUNT;
    for (size_t i = 0; i < SHORTCUT_COUNT; i++) {
        const Shortcut *other = &s->at[i];
        if (other->id != id && other->enabled && is_same_combo(&other->keys, keys))
            return other->id;
    }
    return SHORTCUT_COUNT;
}

// ---- the file

static bool read_shortcut(const Json *j, Shortcut *out) {
    Fields f = fields_of(j), keys = fields_of(json_get(j, "combo"));
    *out = (Shortcut){
        .id = shortcut_by_name(field_str(&f, "action")),
        .enabled = field_bool(&f, "enabled"),
        .keys = {.ctrl = field_bool(&keys, "ctrl"),
                 .alt = field_bool(&keys, "alt"),
                 .shift = field_bool(&keys, "shift")},
    };
    key_normalize(field_str(&keys, "key"), out->keys.key);
    return f.ok && keys.ok && out->id != SHORTCUT_COUNT;
}

// Keeps the order of the file, and the first of those that are there twice. The ones that the file
// does not have follow with their defaults.
static bool read_shortcuts(const Json *list, Shortcut out[SHORTCUT_COUNT]) {
    bool seen[SHORTCUT_COUNT] = {0};
    size_t count = 0;
    JSON_EACH (item, list) {
        Shortcut s;
        if (!read_shortcut(item, &s)) return false;
        if (seen[s.id]) continue;
        seen[s.id] = true;
        out[count++] = s;
    }
    for (ShortcutId id = 0; id < SHORTCUT_COUNT; id++)
        if (!seen[id]) out[count++] = default_shortcut(id);
    return true;
}

Shortcuts shortcuts_load(bool enabled) {
    Arena t = {0};
    Fields f = fields_of(load_json(&t, FILE_NAME));
    Shortcuts s = {
        .enabled = field_bool_or(&f, "enabled", false),
        .under_mouse = field_bool_or(&f, "target_under_cursor", true),
        .menu_keys = field_bool_or(&f, "ez_osd_nav_enabled", true),
        .menu_gamepad = field_bool_or(&f, "gamepad_osd_enabled", false),
    };
    if (!read_shortcuts(field_list_or_none(&f, "bindings"), s.at) || !f.ok) {
        s = shortcuts_defaults();
        s.enabled = enabled;
    }
    arena_release(&t);
    return s;
}

static Json *shortcut_json(Arena *a, const Shortcut *s) {
    Json *keys = json_object(a), *j = json_object(a);
    json_set(keys, "ctrl", json_new_bool(a, s->keys.ctrl));
    json_set(keys, "alt", json_new_bool(a, s->keys.alt));
    json_set(keys, "shift", json_new_bool(a, s->keys.shift));
    json_set(keys, "key", json_new_str(a, s->keys.key));
    json_set(j, "action", json_new_str(a, shortcut_name(s->id)));
    json_set(j, "enabled", json_new_bool(a, s->enabled));
    json_set(j, "combo", keys);
    return j;
}

bool shortcuts_save(const Shortcuts *s, Err *err) {
    Arena t = {0};
    Json *list = json_array(&t), *j = json_object(&t);
    for (size_t i = 0; i < SHORTCUT_COUNT; i++)
        json_add(list, shortcut_json(&t, &s->at[i]));
    json_set(j, "enabled", json_new_bool(&t, s->enabled));
    json_set(j, "target_under_cursor", json_new_bool(&t, s->under_mouse));
    json_set(j, "ez_osd_nav_enabled", json_new_bool(&t, s->menu_keys));
    json_set(j, "gamepad_osd_enabled", json_new_bool(&t, s->menu_gamepad));
    json_set(j, "bindings", list);
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}
