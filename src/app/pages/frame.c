// What surrounds the pages: title bar, navigation and the footer for changes.
#include "pages.h"
#include "app/look.h"
#include "app/monitor_rows.h"
#include "app/monitors_edit.h"
#include "ui/box.h"

// ---- title bar

static Color monitor_dot(Ui *ui, const MonitorView *m, bool is_active) {
    const Palette *palette = ui_colors(ui);
    if (m->is_lost) return palette->love;
    if (!m->is_read) return palette->gold;
    return is_active ? palette->accent : palette->foam;
}

static MonitorHandle monitor_tabs(Ui *ui, const MonitorsView *v) {
    MonitorHandle chosen = v->active;
    for (size_t i = 0; i < v->count; i++) {
        const MonitorHandle handle = v->present[i];
        const MonitorView *m = v->at[handle];
        bool is_active = handle == v->active;
        if (ui_monitor_tab(ui, ui_fmt(ui, "monitor-%d", handle), monitor_label(ui_arena(ui), v, m),
                           monitor_details(ui_arena(ui), m), monitor_dot(ui, m, is_active),
                           is_active))
            chosen = handle;
    }
    return chosen;
}

static void title_bar(Ui *ui, App *a, bool maximized) {
    const MonitorsView *v = &a->monitors;
    ui_title_bar(ui, "AsusDisplay", maximized);
    MonitorHandle chosen = monitor_tabs(ui, v);
    ui_title_bar_right(ui);
    bool identify = v->count > 1 && ui_toolbar_button(ui, "identify", ICON_IDENTIFY, "Identify");
    bool find = ui_toolbar_button(ui, "rescan", ICON_REFRESH,
                                  v->is_searching ? "Scanning…" : "Rescan");
    ui_end(ui);
    if (chosen != v->active) app_show_monitor(a, chosen);
    if (identify) number_the_screens(&a->computer, a->palette);
    if (find) monitors_find_again(&a->monitors);
}

// Ctrl+1 to Ctrl+9
static void monitor_keys(Ui *ui, App *a) {
    const MonitorsView *v = &a->monitors;
    for (size_t i = 0; i < MIN(v->count, 9); i++)
        if (ui_key(ui, MOD_CTRL, '1' + (int)i)) {
            app_show_monitor(a, v->present[i]);
            return;
        }
}

// ---- navigation

static void navigation_items(Ui *ui, const App *a, bool of_monitor, Page *chosen) {
    for (int i = 0; i < PAGE_COUNT; i++) {
        Page page = (Page)i;
        if (page_is_of_monitor(page) != of_monitor || !app_has_page(a, page)) continue;
        if (ui_nav_item(ui, ui_fmt(ui, "nav-%d", i), page_icon(page),
                        page_label(page, a->preferences.language), page == a->page))
            *chosen = page;
    }
}

static void navigation(Ui *ui, App *a) {
    const MonitorView *m = monitors_active(&a->monitors);
    Page chosen = a->page;
    ui_sidebar(ui);
    ui_sidebar_heading(ui, "Active Monitor", m ? m->info.model.name : NULL);
    navigation_items(ui, a, true, &chosen);
    ui_sidebar_line(ui);
    ui_sidebar_heading(ui, "App", NULL);
    navigation_items(ui, a, false, &chosen);
    ui_end(ui);
    if (chosen == a->page) return;
    ui_close_menu(ui);
    app_show_page(a, chosen);
}

// ---- the page

// Instead of settings while there are none.
static void placeholder(Ui *ui, MonitorsView *v, const MonitorView *m) {
    const char *title, *text;
    bool offer_search = false;
    if (!m && v->is_searching) {
        title = "Looking for monitors…";
        text = "This takes a few seconds.";
    } else if (!m) {
        title = "No monitors found";
        text = "Make sure DDC/CI is turned on in your monitor's menu (usually under System Setup), "
               "then rescan.";
        offer_search = true;
    } else if (m->is_lost) {
        title = ui_fmt(ui, "Can't reach %s", m->info.model.name);
        text = "It stopped answering after a driver restart or cable change. Check DDC/CI in the "
               "monitor menu, then rescan.";
        offer_search = true;
    } else {
        title = ui_fmt(ui, "Reading settings from %s…", m->info.model.name);
        text = "This takes a few seconds the first time.";
    }
    if (offer_search && *v->hint) text = v->hint;
    ui_message(ui, title, text);
    if (offer_search && ui_message_button(ui, "rescan-now", "Rescan")) monitors_find_again(v);
    ui_end(ui);
}

static void updating_note(Ui *ui) {
    const Palette *palette = ui_colors(ui);
    ui_box(ui, (Box){.axis = ACROSS,
                     .gap = SPACE_2,
                     .align = ALIGN_CENTER,
                     .pad = PAD(SPACE_4, SPACE_2),
                     .radius = RADIUS_MD,
                     .fill = palette->surface,
                     .border = palette->border_subtle,
                     .border_width = 1});
    ui_dot(ui, 7, palette->foam);
    ui_text_line(ui, "Updating controls…", TYPE_NUM, WEIGHT_REGULAR, palette->foam);
    ui_end(ui);
}

// The pages that make no sense before the monitor's settings were read.
static void settings_page(Ui *ui, App *a, FileErrand *errand) {
    const MonitorView *m = monitors_active(&a->monitors);
    if (!m || !m->is_read || m->is_lost) {
        placeholder(ui, &a->monitors, m);
        return;
    }
    // These have settings that depend on the picture mode.
    bool depends_on_mode = a->page == PAGE_PICTURE || a->page == PAGE_COLOR
                           || a->page == PAGE_GAMING || a->page == PAGE_OLED;
    if (depends_on_mode && m->is_changing_mode) updating_note(ui);
    if (a->page == PAGE_PICTURE)
        picture_page(ui, a);
    else if (a->page == PAGE_OLED)
        oled_page(ui, a);
    else if (a->page == PAGE_SYSTEM)
        system_page(ui, a, errand);
    else
        plain_page(ui, a, a->page);
}

static void page_cards(Ui *ui, App *a, Drafts *drafts) {
    switch (a->page) {
    case PAGE_PICTURE:
    case PAGE_COLOR:
    case PAGE_GAMING:
    case PAGE_OLED:
    case PAGE_SPATIAL:
    case PAGE_INPUTS:
    case PAGE_SYSTEM: settings_page(ui, a, &drafts->errand); break;
    case PAGE_PROART: proart_page(ui, a, &drafts->errand); break;
    case PAGE_ZENSCREEN: zenscreen_page(ui, a); break;
    case PAGE_PROFILES: profiles_page(ui, a, drafts); break;
    case PAGE_SHORTCUTS: shortcuts_page(ui, a); break;
    case PAGE_LIGHTBAR: lightbar_page(ui, &a->lightbar, &drafts->lightbar); break;
    case PAGE_PREFERENCES: preferences_page(ui, a); break;
    case PAGE_COUNT: break;
    }
}

// ---- the footer. Changes reach the monitor at once; here they are kept or taken back

static bool has_footer(const App *a) {
    const MonitorView *m = monitors_active(&a->monitors);
    return m && page_is_of_monitor(a->page) && monitor_has_footer(&a->monitors, m);
}

static void comparing_banner(Ui *ui, const MonitorsView *v) {
    const Color accent = ui_colors(ui)->accent;
    ui_banner(ui, accent, accent, "Previewing saved baseline",
              "Your edits are paused while comparing.");
    if (ui_button(ui, "restore-edited", "Restore Edited", BUTTON_PRIMARY, false))
        monitors_compare(v, false);
    ui_end(ui);
}

static void changes_banner(Ui *ui, MonitorsView *v, size_t changes) {
    const Palette *palette = ui_colors(ui);
    const char *title = changes == 0   ? "No changed settings"
                        : changes == 1 ? "1 changed setting"
                                       : ui_fmt(ui, "%zu changed settings", changes);
    const char *text = changes ? "Applied live — keep as your new baseline or revert."
                               : "Changes apply live. You can keep or revert them here.";
    ui_banner(ui, changes ? palette->gold : palette->border_control, palette->border_control, title,
              text);
    if (ui_button(ui, "revert-all", "Revert all", BUTTON_NORMAL, !changes)) monitors_revert_all(v);
    if (ui_button(ui, "keep-all", "Keep", BUTTON_PRIMARY, !changes)) monitors_keep(v);
    ui_end(ui);
}

static void footer(Ui *ui, App *a) {
    const MonitorView *m = monitors_active(&a->monitors);
    ui_footer(ui);
    if (m->is_comparing)
        comparing_banner(ui, &a->monitors);
    else
        changes_banner(ui, &a->monitors, monitor_changes(&a->monitors, m));
    ui_end(ui);
}

// ---- all of it

static void content(Ui *ui, App *a, Drafts *drafts) {
    ui_content(ui);
    ui_page(ui, ui_fmt(ui, "%d", a->page), NULL);
    new_version_banner(ui, &a->update);
    ui_text(ui, page_label(a->page, a->preferences.language), TYPE_TITLE, WEIGHT_SEMIBOLD,
            ui_colors(ui)->text);
    page_cards(ui, a, drafts);
    ui_end(ui);
    if (has_footer(a)) footer(ui, a);
    ui_end(ui);
}

void draw_app(Ui *ui, App *a, Drafts *drafts, bool maximized) {
    title_bar(ui, a, maximized);
    ui_window_body(ui);
    navigation(ui, a);
    content(ui, a, drafts);
    ui_end(ui);
    draw_dialogs(ui, a, has_footer(a));
    monitor_keys(ui, a);
}
