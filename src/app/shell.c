// What surrounds the pages: title bar, navigation, banners, the footer for changes, the toast and
// the two questions.
#include "base/types.h"
#include "app/pages/pages.h"

// ---- title bar

static Color monitor_dot(const App *a, size_t i) {
    const AppMonitor *m = &a->monitors[i];
    if (m->failed) return palette->love;
    if (!m->loaded) return palette->gold;
    return i == a->active ? palette->accent : palette->foam;
}

static void title_bar(App *a, bool maximized) {
    size_t chosen = a->active;
    ui_title_bar("AsusDisplay", maximized);
    for (size_t i = 0; i < a->monitor_count; i++) {
        const char *label = app_monitor_label(a, i, ui_arena()),
                   *meta = app_monitor_meta(a, i, ui_arena());
        if (ui_monitor_tab(ui_fmt("monitor-%zu", i), label, meta, monitor_dot(a, i),
                           i == a->active))
            chosen = i;
    }
    ui_title_bar_right();
    bool identify = a->monitor_count > 1
                    && ui_toolbar_button("identify", ICON_IDENTIFY, "Identify");
    bool rescan = ui_toolbar_button("rescan", ICON_REFRESH, a->scanning ? "Scanning…" : "Rescan");
    ui_end();
    if (chosen != a->active) app_select_monitor(a, chosen);
    if (identify) app_identify(a);
    if (rescan) app_rescan(a);
}

// ---- navigation

static void navigation_items(const App *a, bool of_monitor, Page *chosen) {
    for (int i = 0; i < PAGE_COUNT; i++) {
        Page p = (Page)i;
        if (page_is_monitor_page(p) != of_monitor || !page_visible(a, p)) continue;
        if (ui_nav_item(ui_fmt("nav-%d", i), page_icon(p), page_label(p, a->settings.language),
                        p == a->page))
            *chosen = p;
    }
}

static void navigation(App *a) {
    const AppMonitor *m = app_monitor(a);
    Page chosen = a->page;
    ui_sidebar();
    ui_sidebar_heading("Active Monitor", m ? m->model : NULL);
    navigation_items(a, true, &chosen);
    ui_sidebar_line();
    ui_sidebar_heading("App", NULL);
    navigation_items(a, false, &chosen);
    ui_end();
    if (chosen == a->page) return;
    ui_close_menu();
    app_show_page(a, chosen);
}

// ---- the page

static void update_banner(App *a) {
    if (!app_update_banner(a)) return;
    const UpdateInfo *u = &a->update;
    bool applying = *a->update_applying, install = false;
    const char *title = applying ? a->update_applying
                                 : ui_fmt("Update available: %s (current v%s)", u->tag,
                                          without_v(u->current));
    ui_banner(palette->accent, palette->accent, title,
              ui_fmt("%s installation", install_label(u->kind)));
    if (update_installs_itself(u))
        install = ui_button("update-now", "Update now", BUTTON_PRIMARY, applying);
    else if (ui_button("update-download", "Download", BUTTON_PRIMARY, false))
        open_url(u->release_url);
    if (ui_button("update-notes", "Notes", BUTTON_NORMAL, false)) open_url(u->release_url);
    bool dismiss = ui_button("update-dismiss", "Dismiss", BUTTON_NORMAL, applying);
    ui_end();
    if (install) app_apply_update(a);
    if (dismiss) app_dismiss_update(a);
}

// Shown instead of settings while there are none.
static void placeholder(App *a, const AppMonitor *m) {
    const char *title, *text;
    bool offer_rescan = false;
    if (!m && a->scanning) {
        title = "Looking for monitors…";
        text = "This takes a few seconds.";
    } else if (!m) {
        title = "No monitors found";
        text =
            "Make sure DDC/CI is turned on in your monitor's menu (usually under System Setup), then rescan.";
        offer_rescan = true;
    } else if (m->failed) {
        title = ui_fmt("Can't reach %s", m->model);
        text =
            "It stopped answering after a driver restart or cable change. Check DDC/CI in the monitor menu, then rescan.";
        offer_rescan = true;
    } else {
        title = ui_fmt("Reading settings from %s…", m->model);
        text = "This takes a few seconds the first time.";
    }
    if (offer_rescan && *a->discovery_hint) text = a->discovery_hint;
    ui_message(title, text);
    if (offer_rescan && ui_message_button("rescan-now", "Rescan")) app_rescan(a);
    ui_end();
}

static void page_cards(App *a) {
    const AppMonitor *m = app_monitor(a);
    switch (a->page) {
    case PAGE_PROART: proart_page(a); break;
    case PAGE_ZENSCREEN: zenscreen_page(a); break;
    case PAGE_PROFILES: profiles_page(a); break;
    case PAGE_HOTKEYS: hotkeys_page(a); break;
    case PAGE_LIGHTBAR: lightbar_page(a); break;
    case PAGE_SETTINGS: settings_page(a); break;
    default:
        if (m && m->loaded && !m->failed)
            feature_page_cards(a, a->page);
        else
            placeholder(a, m);
    }
}

// Changes reach the monitor at once; here they become the new baseline or are taken back.
static void changes_footer(App *a) {
    const AppMonitor *m = app_monitor(a);
    if (!m || !page_is_monitor_page(a->page) || !app_footer_visible(a, a->active)) return;
    ui_footer();
    if (m->comparing) {
        ui_banner(palette->accent, palette->accent, "Previewing saved baseline",
                  "Your edits are paused while comparing.");
        if (ui_button("restore-edited", "Restore Edited", BUTTON_PRIMARY, false))
            app_compare(a, false);
    } else {
        size_t n = app_changed_count(a, a->active);
        const char *title = n == 0   ? "No changed settings"
                            : n == 1 ? "1 changed setting"
                                     : ui_fmt("%zu changed settings", n);
        const char *text = n ? "Applied live — keep as your new baseline or revert."
                             : "Changes apply live. You can keep or revert them here.";
        ui_banner(n ? palette->gold : palette->border_control, palette->border_control, title,
                  text);
        if (ui_button("revert-all", "Revert all", BUTTON_NORMAL, !n)) app_revert_all(a);
        if (ui_button("keep-all", "Keep", BUTTON_PRIMARY, !n)) app_keep_all(a);
    }
    ui_end();
    ui_end();
}

static void content(App *a) {
    ui_content();
    ui_page(ui_fmt("%d", a->page), NULL);
    update_banner(a);
    ui_text(page_label(a->page, a->settings.language), TYPE_TITLE, WEIGHT_SEMIBOLD, palette->text);
    page_cards(a);
    ui_end();
    changes_footer(a);
    ui_end();
}

// ---- above everything else

static void toast(App *a) {
    if (!a->toast.visible) return;
    bool footer = page_is_monitor_page(a->page) && a->active < a->monitor_count
                  && app_footer_visible(a, a->active);
    const char *action = a->toast.undo == UNDO_NONE ? NULL : "Undo";
    if (ui_toast("toast", a->toast.message, a->toast.is_error, action, footer ? FOOTER_HEIGHT : 0))
        app_undo(a);
}

static void confirm_dialog(App *a) {
    if (!a->confirm.visible) return;
    bool cancel = ui_dialog("confirm", 420, a->confirm.title, a->confirm.body);
    ui_dialog_buttons();
    cancel |= ui_button("confirm-cancel", "Cancel", BUTTON_PRIMARY, false);
    bool confirm = ui_button("confirm-go", a->confirm.confirm_label, BUTTON_DANGER, false);
    ui_end();
    ui_end();
    if (cancel)
        app_dismiss(a);
    else if (confirm)
        app_confirm(a);
}

static void quit_dialog(App *a) {
    if (a->quit_dialog == QUIT_NONE) return;
    if (a->quit_dialog == QUIT_REVERTING) {
        ui_dialog("quit", 440, "Reverting changes…",
                  "Restoring your saved monitor baseline before quitting…");
        ui_end();
        return;
    }
    const char *summary = app_changes_summary(a, ui_arena());
    const char *text =
        *summary
            ? ui_fmt(
                  "Changed on %s. Your monitor already has these applied — keep them or revert before quitting?",
                  summary)
            : "Your monitor already has these changes applied. Keep them or revert before quitting?";
    bool cancel = ui_dialog("quit", 440, "Keep monitor changes?", text);
    ui_dialog_buttons();
    cancel |= ui_button("quit-cancel", "Cancel", BUTTON_NORMAL, false);
    bool revert = ui_button("quit-revert", "Revert & Quit", BUTTON_DANGER, false);
    bool keep = ui_button("quit-keep", "Keep & Quit", BUTTON_PRIMARY, false);
    ui_end();
    ui_end();
    if (cancel)
        app_quit_cancel(a);
    else if (revert)
        app_quit_revert(a);
    else if (keep)
        app_quit_keep(a);
}

// Ctrl+1 to Ctrl+9
static void monitor_keys(App *a) {
    for (size_t i = 0; i < MIN(a->monitor_count, 9); i++)
        if (ui_key(MOD_CTRL, '1' + (int)i)) {
            app_select_monitor(a, i);
            return;
        }
}

void draw_app(App *a, bool maximized) {
    title_bar(a, maximized);
    ui_window_body();
    navigation(a);
    content(a);
    ui_end();
    toast(a);
    confirm_dialog(a);
    quit_dialog(a);
    monitor_keys(a);
}
