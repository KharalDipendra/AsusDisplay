#include "setting.h"
#include "codes.h"
#include "base/text.h"

static const struct {
    // Not a pointer, which would take more room than the longest key.
    char key[26];
    u8 group, traits;
} KNOWN[] = {
#define X(id, key, group, traits) [SETTING_##id] = {key, GROUP_##group, traits},
    SETTINGS(X)
#undef X
};

const char *setting_key(SettingId id) {
    return KNOWN[id].key;
}

SettingId setting_by_key(const char *key) {
    for (SettingId id = 0; id < SETTING_COUNT; id++)
        if (str_eqi(KNOWN[id].key, key)) return id;
    return SETTING_NONE;
}

Group setting_group(SettingId id) {
    return KNOWN[id].group;
}

bool setting_is(SettingId id, u8 trait) {
    return KNOWN[id].traits & trait;
}

const char *group_name(Group group) {
    static const char *const NAMES[] = {
        [GROUP_PICTURE] = "Picture", [GROUP_COLOR] = "Color",       [GROUP_HDR] = "HDR",
        [GROUP_GAMING] = "Gaming",   [GROUP_GAMEPLUS] = "GamePlus", [GROUP_OLED_CARE] = "OLED Care",
        [GROUP_SPATIAL] = "Spatial", [GROUP_SYSTEM] = "System",     [GROUP_PIP] = "PIP",
        [GROUP_OSD] = "OSD",         [GROUP_INFO] = "Info",
    };
    return NAMES[group];
}

const char *kind_name(SettingKind kind) {
    static const char *const NAMES[] = {
        [SLIDER] = "continuous", [CHOICE] = "enum", [SWITCH] = "toggle",
        [ACTION] = "action",     [INFO] = "info",
    };
    return NAMES[kind];
}

bool setting_is_changeable(const Setting *s) {
    return s->kind != ACTION && s->kind != INFO && !(s->flags & ASKS_FIRST);
}

const Choice *choice_with_value(const Setting *s, u16 value) {
    for (size_t i = 0; i < s->choice_count; i++)
        if (s->choices[i].value == value) return &s->choices[i];
    if (s->id != SETTING_MODE || s->code != VCP_PROART_PRESET) return NULL;
    // The high byte alone tells a ProArt preset. The low one can be a variant that is not listed.
    for (size_t i = 0; i < s->choice_count; i++)
        if (s->choices[i].value >> 8 == value >> 8) return &s->choices[i];
    return NULL;
}

const Choice *choice_named(const Setting *s, const char *name) {
    for (size_t i = 0; i < s->choice_count; i++)
        if (str_eqi(s->choices[i].name, name)) return &s->choices[i];
    return NULL;
}
