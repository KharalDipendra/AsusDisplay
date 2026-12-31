// What surrounds the pages: title bar, navigation, banners, the footer for changes, the toast and
// the two questions.
#include "base/types.h"
#include "app/pages/pages.h"

// ---- title bar

static Color monitor_dot(Ui *ui, const App *a, size_t i) {
    const Palette *palette = ui_colors(ui);
    const AppMonitor *m = &a->monitors[i];
    if (m->failed) return palette->love;
    if (!m->loaded) return palette->gold;
    return i == a->active ? palette->accent : palette->foam;
}

static void title_bar(Ui *ui, App *a, bool maximized) {
    size_t chosen = a->active;
    ui_title_bar(ui, "AsusDisplay", maximized);
    for (size_t i = 0; i < a->monitor_count; i++) {
        const char *label = app_monitor_label(a, i, ui_arena(ui)),
                   *meta = app_monitor_meta(a, i, ui_arena(ui));
        if (ui_monitor_tab(ui, ui_fmt(ui, "monitor-%zu", i), label, meta, monitor_dot(ui, a, i),
                           i == a->active))
            chosen = i;
    }
    ui_title_bar_right(ui);
    bool identify = a->monitor_count > 1
                    && ui_toolbar_button(ui, "identify", ICON_IDENTIFY, "Identify");
    bool rescan = ui_toolbar_button(ui, "rescan", ICON_REFRESH,
                                    a->scanning ? "Scanning…" : "Rescan");
    ui_end(ui);
    if (chosen != a->active) app_select_monitor(a, chosen);
    if (identify) app_identify(a);
    if (rescan) app_rescan(a);
}

// ---- navigation

static void navigation_items(Ui *ui, const App *a, bool of_monitor, Page *chosen) {
    for (int i = 0; i < PAGE_COUNT; i++) {
        Page p = (Page)i;
        if (page_is_monitor_page(p) != of_monitor || !page_visible(a, p)) continue;
        if (ui_nav_item(ui, ui_fmt(ui, "nav-%d", i), page_icon(p),
                        page_label(p, a->settings.language), p == a->page))
            *chosen = p;
    }
}

static void navigation(Ui *ui, App *a) {
    const AppMonitor *m = app_monitor(a);
    Page chosen = a->page;
    ui_sidebar(ui);
    ui_sidebar_heading(ui, "Active Monitor", m ? m->model : NULL);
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

static void update_banner(Ui *ui, App *a) {
    const Palette *palette = ui_colors(ui);
    if (!app_update_banner(a)) return;
    const UpdateInfo *u = &a->update;
    bool applying = *a->update_applying, install = false;
    const char *title = applying ? a->update_applying
                                 : ui_fmt(ui, "Update available: %s (current v%s)", u->tag,
                                          without_v(u->current));
    ui_banner(ui, palette->accent, palette->accent, title,
              ui_fmt(ui, "%s installation", install_label(u->kind)));
    if (update_installs_itself(u))
        install = ui_button(ui, "update-now", "Update now", BUTTON_PRIMARY, applying);
    else if (ui_button(ui, "update-download", "Download", BUTTON_PRIMARY, false))
        open_url(u->release_url);
    if (ui_button(ui, "update-notes", "Notes", BUTTON_NORMAL, false)) open_url(u->release_url);
    bool dismiss = ui_button(ui, "update-dismiss", "Dismiss", BUTTON_NORMAL, applying);
    ui_end(ui);
    if (install) app_apply_update(a);
    if (dismiss) app_dismiss_update(a);
}

// Shown instead of settings while there are none.
static void placeholder(Ui *ui, App *a, const AppMonitor *m) {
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
        title = ui_fmt(ui, "Can't reach %s", m->model);
        text =
            "It stopped answering after a driver restart or cable change. Check DDC/CI in the monitor menu, then rescan.";
        offer_rescan = true;
    } else {
        title = ui_fmt(ui, "Reading settings from %s…", m->model);
        text = "This takes a few seconds the first time.";
    }
    if (offer_rescan && *a->discovery_hint) text = a->discovery_hint;
    ui_message(ui, title, text);
    if (offer_rescan && ui_message_button(ui, "rescan-now", "Rescan")) app_rescan(a);
    ui_end(ui);
}

static void page_cards(Ui *ui, App *a) {
    const AppMonitor *m = app_monitor(a);
    switch (a->page) {
    case PAGE_PROART: proart_page(ui, a); break;
    case PAGE_ZENSCREEN: zenscreen_page(ui, a); break;
    case PAGE_PROFILES: profiles_page(ui, a); break;
    case PAGE_HOTKEYS: hotkeys_page(ui, a); break;
    case PAGE_LIGHTBAR: lightbar_page(ui, a); break;
    case PAGE_SETTINGS: settings_page(ui, a); break;
    default:
        if (m && m->loaded && !m->failed)
            feature_page_cards(ui, a, a->page);
        else
            placeholder(ui, a, m);
    }
}

// Changes reach the monitor at once; here they become the new baseline or are taken back.
static void changes_footer(Ui *ui, App *a) {
    const Palette *palette = ui_colors(ui);
    const AppMonitor *m = app_monitor(a);
    if (!m || !page_is_monitor_page(a->page) || !app_footer_visible(a, a->active)) return;
    ui_footer(ui);
    if (m->comparing) {
        ui_banner(ui, palette->accent, palette->accent, "Previewing saved baseline",
                  "Your edits are paused while comparing.");
        if (ui_button(ui, "restore-edited", "Restore Edited", BUTTON_PRIMARY, false))
            app_compare(a, false);
    } else {
        size_t n = app_changed_count(a, a->active);
        const char *title = n == 0   ? "No changed settings"
                            : n == 1 ? "1 changed setting"
                                     : ui_fmt(ui, "%zu changed settings", n);
        const char *text = n ? "Applied live — keep as your new baseline or revert."
                             : "Changes apply live. You can keep or revert them here.";
        ui_banner(ui, n ? palette->gold : palette->border_control, palette->border_control, title,
                  text);
        if (ui_button(ui, "revert-all", "Revert all", BUTTON_NORMAL, !n)) app_revert_all(a);
        if (ui_button(ui, "keep-all", "Keep", BUTTON_PRIMARY, !n)) app_keep_all(a);
    }
    ui_end(ui);
    ui_end(ui);
}

static void content(Ui *ui, App *a) {
    ui_content(ui);
    ui_page(ui, ui_fmt(ui, "%d", a->page), NULL);
    update_banner(ui, a);
    ui_text(ui, page_label(a->page, a->settings.language), TYPE_TITLE, WEIGHT_SEMIBOLD,
            ui_colors(ui)->text);
    page_cards(ui, a);
    ui_end(ui);
    changes_footer(ui, a);
    ui_end(ui);
}

// ---- above everything else

static void toast(Ui *ui, App *a) {
    if (!a->toast.visible) return;
    bool footer = page_is_monitor_page(a->page) && a->active < a->monitor_count
                  && app_footer_visible(a, a->active);
    const char *action = a->toast.undo == UNDO_NONE ? NULL : "Undo";
    if (ui_toast(ui, "toast", a->toast.message, a->toast.is_error, action,
                 footer ? FOOTER_HEIGHT : 0))
        app_undo(a);
}

static void confirm_dialog(Ui *ui, App *a) {
    if (!a->confirm.visible) return;
    bool cancel = ui_dialog(ui, "confirm", 420, a->confirm.title, a->confirm.body);
    ui_dialog_buttons(ui);
    cancel |= ui_button(ui, "confirm-cancel", "Cancel", BUTTON_PRIMARY, false);
    bool confirm = ui_button(ui, "confirm-go", a->confirm.confirm_label, BUTTON_DANGER, false);
    ui_end(ui);
    ui_end(ui);
    if (cancel)
        app_dismiss(a);
    else if (confirm)
        app_confirm(a);
}

static void quit_dialog(Ui *ui, App *a) {
    if (a->quit_dialog == QUIT_NONE) return;
    if (a->quit_dialog == QUIT_REVERTING) {
        ui_dialog(ui, "quit", 440, "Reverting changes…",
                  "Restoring your saved monitor baseline before quitting…");
        ui_end(ui);
        return;
    }
    const char *summary = app_changes_summary(a, ui_arena(ui));
    const char *text =
        *summary
            ? ui_fmt(
                  ui,
                  "Changed on %s. Your monitor already has these applied — keep them or revert before quitting?",
                  summary)
            : "Your monitor already has these changes applied. Keep them or revert before quitting?";
    bool cancel = ui_dialog(ui, "quit", 440, "Keep monitor changes?", text);
    ui_dialog_buttons(ui);
    cancel |= ui_button(ui, "quit-cancel", "Cancel", BUTTON_NORMAL, false);
    bool revert = ui_button(ui, "quit-revert", "Revert & Quit", BUTTON_DANGER, false);
    bool keep = ui_button(ui, "quit-keep", "Keep & Quit", BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_end(ui);
    if (cancel)
        app_quit_cancel(a);
    else if (revert)
        app_quit_revert(a);
    else if (keep)
        app_quit_keep(a);
}

// Ctrl+1 to Ctrl+9
static void monitor_keys(Ui *ui, App *a) {
    for (size_t i = 0; i < MIN(a->monitor_count, 9); i++)
        if (ui_key(ui, MOD_CTRL, '1' + (int)i)) {
            app_select_monitor(a, i);
            return;
        }
}

void draw_app(Ui *ui, App *a, bool maximized) {
    title_bar(ui, a, maximized);
    ui_window_body(ui);
    navigation(ui, a);
    content(ui, a);
    ui_end(ui);
    toast(ui, a);
    confirm_dialog(ui, a);
    quit_dialog(ui, a);
    monitor_keys(ui, a);
}
