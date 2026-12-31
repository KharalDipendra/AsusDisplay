// The 13 pages: their names, when they are shown, and which setting goes where.
#include "app.h"
#include "base/text.h"

typedef struct {
    const char *name, *other_names[3];
    TextKey text;
    Icon icon;
} PageInfo;

static const PageInfo PAGES[PAGE_COUNT] = {
    [PAGE_PICTURE] = {"picture", {NULL}, TR_PICTURE, ICON_SUN},
    [PAGE_COLOR] = {"color", {"colour"}, TR_COLOR, ICON_DROP},
    [PAGE_GAMING] = {"gaming", {NULL}, TR_GAMING, ICON_CROSSHAIR},
    [PAGE_OLED] = {"oled", {"oled-care", "oledcare"}, TR_OLED, ICON_SHIELD},
    [PAGE_SPATIAL] = {"spatial", {"glasses", "airvision"}, TR_SPATIAL, ICON_GLASSES},
    [PAGE_INPUTS] = {"inputs", {"input"}, TR_INPUTS, ICON_PIP},
    [PAGE_PROART] = {"proart", {"calibration", "dial"}, TR_PROART, ICON_DIAL},
    [PAGE_ZENSCREEN] = {"zenscreen", {"battery"}, TR_ZENSCREEN, ICON_BATTERY},
    [PAGE_SYSTEM] = {"system", {NULL}, TR_SYSTEM, ICON_MONITOR},
    [PAGE_PROFILES] = {"profiles", {"profile"}, TR_PROFILES, ICON_LAYERS},
    [PAGE_HOTKEYS] = {"hotkeys", {"hotkey"}, TR_HOTKEYS, ICON_KEYBOARD},
    [PAGE_LIGHTBAR] = {"lightbar", {"light-bar"}, TR_LIGHTBAR, ICON_LIGHTBAR},
    [PAGE_SETTINGS] = {"settings", {"setting"}, TR_SETTINGS, ICON_GEAR},
};

const char *page_label(Page p, Language l) {
    return tr(l, PAGES[p].text);
}
Icon page_icon(Page p) {
    return PAGES[p].icon;
}
bool page_is_monitor_page(Page p) {
    return p <= PAGE_SYSTEM;
}

static bool page_has_name(const PageInfo *p, const char *name) {
    if (str_eqi(p->name, name)) return true;
    for (size_t i = 0; i < COUNT(p->other_names) && p->other_names[i]; i++)
        if (str_eqi(p->other_names[i], name)) return true;
    return false;
}
bool page_parse(const char *name, Page *out) {
    if (!name) return false;
    Arena t = {0};
    const char *word = str_trim(&t, name);
    bool found = false;
    for (int i = 0; i < PAGE_COUNT && !found; i++) {
        found = page_has_name(&PAGES[i], word);
        if (found) *out = (Page)i;
    }
    arena_release(&t);
    return found;
}

// ---- which setting goes where

static bool is_input_switch(const Feature *f) {
    return str_eq(f->key, "input") || str_eq(f->key, "kvm");
}

Page feature_page(const Feature *f) {
    static const struct {
        const char *group;
        Page page;
    } GROUPS[] = {
        {"PIP", PAGE_INPUTS},     {"Picture", PAGE_PICTURE}, {"HDR", PAGE_PICTURE},
        {"Color", PAGE_COLOR},    {"Gaming", PAGE_GAMING},   {"GamePlus", PAGE_GAMING},
        {"OLED Care", PAGE_OLED}, {"Spatial", PAGE_SPATIAL},
    };
    if (is_input_switch(f)) return PAGE_INPUTS;
    for (size_t i = 0; i < COUNT(GROUPS); i++)
        if (str_eq(f->group, GROUPS[i].group)) return GROUPS[i].page;
    return PAGE_SYSTEM;
}

const char *feature_section(const Feature *f) {
    if (is_input_switch(f)) return "Input";
    if (str_eq(f->group, "PIP")) return "Picture in Picture";
    if (str_eq(f->group, "OSD")) return "On-Screen Menu";
    if (str_eq(f->group, "Info")) return "About This Monitor";
    return f->group;
}

bool feature_hidden(const Feature *f) {
    return str_eq(f->key, "vcp-version") || str_eq(f->key, "osd");
}
