#include "navigation.h"
#include "words.h"
#include "base/text.h"

typedef struct {
    const char *name, *other_names[2];
    Word label;
    Icon icon;
} PageInfo;

static const PageInfo PAGES[PAGE_COUNT] = {
    [PAGE_PICTURE] = {"picture", {NULL}, WORD_PICTURE, ICON_SUN},
    [PAGE_COLOR] = {"color", {"colour"}, WORD_COLOR, ICON_DROP},
    [PAGE_GAMING] = {"gaming", {NULL}, WORD_GAMING, ICON_CROSSHAIR},
    [PAGE_OLED] = {"oled", {"oled-care", "oledcare"}, WORD_OLED, ICON_SHIELD},
    [PAGE_SPATIAL] = {"spatial", {"glasses", "airvision"}, WORD_SPATIAL, ICON_GLASSES},
    [PAGE_INPUTS] = {"inputs", {"input"}, WORD_INPUTS, ICON_PIP},
    [PAGE_PROART] = {"proart", {"calibration", "dial"}, WORD_PROART, ICON_DIAL},
    [PAGE_ZENSCREEN] = {"zenscreen", {"battery"}, WORD_ZENSCREEN, ICON_BATTERY},
    [PAGE_SYSTEM] = {"system", {NULL}, WORD_SYSTEM, ICON_MONITOR},
    [PAGE_PROFILES] = {"profiles", {"profile"}, WORD_PROFILES, ICON_LAYERS},
    [PAGE_SHORTCUTS] = {"hotkeys", {"hotkey"}, WORD_SHORTCUTS, ICON_KEYBOARD},
    [PAGE_LIGHTBAR] = {"lightbar", {"light-bar"}, WORD_LIGHTBAR, ICON_LIGHTBAR},
    [PAGE_PREFERENCES] = {"settings", {"setting"}, WORD_PREFERENCES, ICON_GEAR},
};

const char *page_label(Page p, Language l) {
    return word_in(l, PAGES[p].label);
}

Icon page_icon(Page p) {
    return PAGES[p].icon;
}

bool page_is_of_monitor(Page p) {
    return p <= PAGE_SYSTEM;
}

static bool page_is_called(const PageInfo *p, const char *name) {
    if (str_is(name, p->name)) return true;
    for (size_t i = 0; i < COUNT(p->other_names); i++)
        if (p->other_names[i] && str_is(name, p->other_names[i])) return true;
    return false;
}

bool page_named(const char *name, Page *out) {
    if (!name) return false;
    for (int p = 0; p < PAGE_COUNT; p++) {
        if (!page_is_called(&PAGES[p], name)) continue;
        *out = (Page)p;
        return true;
    }
    return false;
}

// ---- which setting goes where

// They belong to the system group, but people look for them beside the picture-in-picture sources.
static bool chooses_input(SettingId id) {
    return id == SETTING_INPUT || id == SETTING_KVM;
}

Page setting_page(SettingId id) {
    if (chooses_input(id)) return PAGE_INPUTS;
    switch (setting_group(id)) {
    case GROUP_PICTURE:
    case GROUP_HDR: return PAGE_PICTURE;
    case GROUP_COLOR: return PAGE_COLOR;
    case GROUP_GAMING:
    case GROUP_GAMEPLUS: return PAGE_GAMING;
    case GROUP_OLED_CARE: return PAGE_OLED;
    case GROUP_SPATIAL: return PAGE_SPATIAL;
    case GROUP_PIP: return PAGE_INPUTS;
    case GROUP_SYSTEM:
    case GROUP_OSD:
    case GROUP_INFO: break;
    }
    return PAGE_SYSTEM;
}

const char *setting_section(SettingId id) {
    if (chooses_input(id)) return "Input";
    switch (setting_group(id)) {
    case GROUP_PIP: return "Picture in Picture";
    case GROUP_OSD: return "On-Screen Menu";
    case GROUP_INFO: return "About This Monitor";
    default: return group_name(setting_group(id));
    }
}

bool setting_is_hidden(SettingId id) {
    return id == SETTING_TABLE_VERSION || id == SETTING_OSD_KEYS;
}

// ---- which pages there are

static bool has_settings_for(const MonitorView *m, Page page) {
    for (size_t i = 0; i < SETTING_COUNT; i++) {
        SettingId id = (SettingId)i;
        if (m->rows[i].state.setting && setting_page(id) == page && !setting_is_hidden(id))
            return true;
    }
    return false;
}

static bool page_exists(Page page, const MonitorView *m, bool has_lightbar, bool has_dial) {
    switch (page) {
    case PAGE_PICTURE:
    case PAGE_PROFILES:
    case PAGE_SHORTCUTS:
    case PAGE_PREFERENCES: return true;
    case PAGE_LIGHTBAR: return has_lightbar;
    case PAGE_PROART:
        if (has_dial) return true;
        return m && (m->info.model.line == LINE_PROART || m->info.model.is_self_calibrating);
    case PAGE_ZENSCREEN: return m && m->info.model.line == LINE_PORTABLE;
    case PAGE_SPATIAL: return m && m->info.model.is_dock;
    default: return m && has_settings_for(m, page);
    }
}

u32 pages_there_are(const MonitorView *active, bool has_lightbar, bool has_dial) {
    u32 pages = 0;
    for (int p = 0; p < PAGE_COUNT; p++)
        if (page_exists((Page)p, active, has_lightbar, has_dial)) pages |= 1u << p;
    return pages;
}
