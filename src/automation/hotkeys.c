#include "hotkeys.h"
#include "../base/fields.h"
#include "../platform/platform.h"

static const char FILE_NAME[] = "hotkeys.json";

// In the order of HotkeyAction. Every default uses Ctrl+Alt.
static const struct { const char *id, *label, *key; bool shift, enabled; } ACTIONS[HK_COUNT] = {
    [HK_EZ_OSD_TOGGLE]       = {"ez-osd-toggle",       "EZ OSD Menu (Open / Cycle)", "0",        false, true},
    [HK_BRIGHTNESS_UP]       = {"brightness-up",       "Brightness +5",              "Up",       false, true},
    [HK_BRIGHTNESS_DOWN]     = {"brightness-down",     "Brightness -5",              "Down",     false, true},
    [HK_TOGGLE_CROSSHAIR]    = {"toggle-crosshair",    "Toggle Crosshair",           "C",        false, true},
    [HK_CYCLE_FPS_COUNTER]   = {"cycle-fps-counter",   "Cycle FPS Counter",          "F",        false, true},
    [HK_CYCLE_INPUT]         = {"cycle-input",         "Cycle Input Source",         "K",        false, true},
    [HK_CONTRAST_UP]         = {"contrast-up",         "Contrast +5",                "PageUp",   false, false},
    [HK_CONTRAST_DOWN]       = {"contrast-down",       "Contrast -5",                "PageDown", false, false},
    [HK_SATURATION_UP]       = {"saturation-up",       "Saturation +5",              "S",        false, false},
    [HK_SATURATION_DOWN]     = {"saturation-down",     "Saturation -5",              "S",        true,  false},
    [HK_OVERDRIVE_UP]        = {"overdrive-up",        "OverDrive +1",               "O",        false, false},
    [HK_OVERDRIVE_DOWN]      = {"overdrive-down",      "OverDrive -1",               "O",        true,  false},
    [HK_BLUE_LIGHT_UP]       = {"blue-light-up",       "Blue Light Filter +1",       "B",        false, false},
    [HK_BLUE_LIGHT_DOWN]     = {"blue-light-down",     "Blue Light Filter -1",       "B",        true,  false},
    [HK_SHADOW_BOOST_UP]     = {"shadow-boost-up",     "Shadow Boost +1",            "H",        false, false},
    [HK_SHADOW_BOOST_DOWN]   = {"shadow-boost-down",   "Shadow Boost -1",            "H",        true,  false},
    [HK_TOGGLE_ASCR]         = {"toggle-ascr",         "Toggle ASCR",                "A",        false, false},
    [HK_TOGGLE_PIP_PBP]      = {"toggle-pip-pbp",      "Toggle PIP / PBP",           "P",        false, false},
    [HK_TOGGLE_KVM]          = {"toggle-kvm",          "Toggle Smart KVM",           "M",        false, false},
    [HK_SWITCH_KVM_USB]      = {"switch-kvm-usb",      "Switch KVM USB-B / USB-C",   "U",        false, false},
    [HK_TOGGLE_POWER_SAVING] = {"toggle-power-saving", "Toggle Power Saving",        "E",        false, false},
};

const char *hotkey_label(HotkeyAction a) { return ACTIONS[a].label; }
const char *hotkey_id(HotkeyAction a) { return ACTIONS[a].id; }

static int find_action(const char *id) {
    for (int i = 0; i < HK_COUNT; i++) if (str_eq(ACTIONS[i].id, id)) return i;
    return -1;
}

// ---------------------------------------------------------------- keys

void key_normalize(const char *key, char out[16]) {
    static const struct { const char *other, *name; } NAMES[] = {
        {"up", "Up"}, {"arrowup", "Up"}, {"down", "Down"}, {"arrowdown", "Down"}, {"left", "Left"}, {"arrowleft", "Left"},
        {"right", "Right"}, {"arrowright", "Right"}, {"pageup", "PageUp"}, {"prior", "PageUp"}, {"pagedown", "PageDown"},
        {"next", "PageDown"}, {"enter", "Enter"}, {"return", "Enter"}, {"backspace", "Backspace"}, {"back", "Backspace"},
        {"space", "Space"}, {"tab", "Tab"}, {"f1", "F1"}, {"f2", "F2"}, {"f3", "F3"}, {"f4", "F4"}, {"f5", "F5"}, {"f6", "F6"},
        {"f7", "F7"}, {"f8", "F8"}, {"f9", "F9"}, {"f10", "F10"}, {"f11", "F11"}, {"f12", "F12"},
    };
    char word[16];
    while (is_space((u8)*key)) key++;
    copy_text(word, sizeof word, key);
    size_t n = strlen(word);
    while (n && is_space((u8)word[n - 1])) n--;
    word[n] = 0;
    for (char *c = word; *c; c++) *c = (char)to_lower(*c);
    if (n == 1) word[0] = (char)to_upper(word[0]);
    const char *name = word;
    for (size_t i = 0; i < COUNT(NAMES); i++) if (str_eq(word, NAMES[i].other)) name = NAMES[i].name;
    copy_text(out, sizeof word, name);
}

void combo_label(const KeyCombo *c, char out[48]) {
    if (!*c->key) { strcpy(out, "Unassigned"); return; }
    *out = 0;
    if (c->ctrl) strcat(out, "Ctrl+");
    if (c->alt) strcat(out, "Alt+");
    if (c->shift) strcat(out, "Shift+");
    strcat(out, c->key);
}

static bool has_modifier(const KeyCombo *c) { return c->ctrl || c->alt || c->shift; }
bool combo_valid(const KeyCombo *c) { return has_modifier(c) && *c->key; }

static bool same_combo(const KeyCombo *a, const KeyCombo *b) {
    char key_a[16], key_b[16];
    if (a->ctrl != b->ctrl || a->alt != b->alt || a->shift != b->shift) return false;
    key_normalize(a->key, key_a);
    key_normalize(b->key, key_b);
    return *key_a && str_eq(key_a, key_b);
}

int hotkeys_conflict(const Hotkeys *h, HotkeyAction a, const KeyCombo *c) {
    if (!has_modifier(c)) return -1;
    for (size_t i = 0; i < HK_COUNT; i++) {
        const HotkeyBinding *b = &h->bindings[i];
        if (b->action != a && b->enabled && same_combo(&b->combo, c)) return (int)b->action;
    }
    return -1;
}

// ---------------------------------------------------------------- settings file

static HotkeyBinding default_binding(int action) {
    HotkeyBinding b = {(HotkeyAction)action, ACTIONS[action].enabled, {.ctrl = true, .alt = true, .shift = ACTIONS[action].shift}};
    copy_text(b.combo.key, sizeof b.combo.key, ACTIONS[action].key);
    return b;
}

Hotkeys hotkeys_defaults(void) {
    Hotkeys h = {.target_under_cursor = true, .ez_osd_nav = true};
    for (int i = 0; i < HK_COUNT; i++) h.bindings[i] = default_binding(i);
    return h;
}

static bool read_binding(const Json *j, HotkeyBinding *out) {
    Fields f = fields_of(j), combo = fields_of(json_get(j, "combo"));
    int action = find_action(field_str(&f, "action"));
    *out = (HotkeyBinding){
        .action = (HotkeyAction)action,
        .enabled = field_bool(&f, "enabled"),
        .combo = {.ctrl = field_bool(&combo, "ctrl"), .alt = field_bool(&combo, "alt"), .shift = field_bool(&combo, "shift")},
    };
    key_normalize(field_str(&combo, "key"), out->combo.key);
    return f.ok && combo.ok && action >= 0;
}

// Keeps the order of the file and the first binding of each action, then adds the actions the file does not have.
static bool read_bindings(const Json *list, HotkeyBinding out[HK_COUNT]) {
    bool seen[HK_COUNT] = {0};
    size_t count = 0;
    JSON_EACH(item, list) {
        HotkeyBinding b;
        if (!read_binding(item, &b)) return false;
        if (seen[b.action]) continue;
        seen[b.action] = true;
        out[count++] = b;
    }
    for (int i = 0; i < HK_COUNT; i++) if (!seen[i]) out[count++] = default_binding(i);
    return true;
}

Hotkeys hotkeys_load(bool fallback_enabled) {
    Arena t = {0};
    Fields f = fields_of(load_json(&t, FILE_NAME));
    Hotkeys h = {
        .enabled = field_bool_or(&f, "enabled", false),
        .target_under_cursor = field_bool_or(&f, "target_under_cursor", true),
        .ez_osd_nav = field_bool_or(&f, "ez_osd_nav_enabled", true),
        .gamepad_osd = field_bool_or(&f, "gamepad_osd_enabled", false),
    };
    if (!read_bindings(field_list_or_none(&f, "bindings"), h.bindings) || !f.ok) {
        h = hotkeys_defaults();
        h.enabled = fallback_enabled;
    }
    arena_release(&t);
    return h;
}

static Json *binding_json(Arena *a, const HotkeyBinding *b) {
    Json *combo = json_object(a), *j = json_object(a);
    json_set(combo, "ctrl", json_new_bool(a, b->combo.ctrl));
    json_set(combo, "alt", json_new_bool(a, b->combo.alt));
    json_set(combo, "shift", json_new_bool(a, b->combo.shift));
    json_set(combo, "key", json_new_str(a, b->combo.key));
    json_set(j, "action", json_new_str(a, hotkey_id(b->action)));
    json_set(j, "enabled", json_new_bool(a, b->enabled));
    json_set(j, "combo", combo);
    return j;
}

bool hotkeys_save(const Hotkeys *h, Err *err) {
    Arena t = {0};
    Json *bindings = json_array(&t), *j = json_object(&t);
    for (size_t i = 0; i < HK_COUNT; i++) json_add(bindings, binding_json(&t, &h->bindings[i]));
    json_set(j, "enabled", json_new_bool(&t, h->enabled));
    json_set(j, "target_under_cursor", json_new_bool(&t, h->target_under_cursor));
    json_set(j, "ez_osd_nav_enabled", json_new_bool(&t, h->ez_osd_nav));
    json_set(j, "gamepad_osd_enabled", json_new_bool(&t, h->gamepad_osd));
    json_set(j, "bindings", bindings);
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}
