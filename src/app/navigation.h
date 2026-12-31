// The 13 pages: their names, when they are shown, and which setting goes where.
#pragma once
#include "draw/icons.h"
#include "monitors_view.h"
#include "saved/language.h"

typedef enum {
    // Of a monitor.
    PAGE_PICTURE,
    PAGE_COLOR,
    PAGE_GAMING,
    PAGE_OLED,
    PAGE_SPATIAL,
    PAGE_INPUTS,
    PAGE_PROART,
    PAGE_ZENSCREEN,
    PAGE_SYSTEM,
    // Of the app.
    PAGE_PROFILES,
    PAGE_SHORTCUTS,
    PAGE_LIGHTBAR,
    PAGE_PREFERENCES,
    PAGE_COUNT
} Page;

const char *page_label(Page p, Language l);
Icon page_icon(Page p);
// Listed under the monitor rather than under the app.
bool page_is_of_monitor(Page p);
// One bit for each page that has something to show. `active` may be NULL. Until a monitor's
// settings were read, its pages of settings are missing.
u32 pages_there_are(const MonitorView *active, bool has_lightbar, bool has_dial);
// A word a person may type, such as "colour".
bool page_named(const char *name, Page *out);

Page setting_page(SettingId id);
// The heading of the card it goes in.
const char *setting_section(SettingId id);
// Never on a page.
bool setting_is_hidden(SettingId id);
