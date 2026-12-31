// About a new version of this program: a banner above every page, and a row among the preferences.
#include "pages.h"
#include "desktop/links.h"
#include "version.h"

void new_version_banner(Ui *ui, UpdateView *v) {
    const UpdateInfo *u = &v->info;
    if (!update_has_banner(v)) return;
    bool is_installing = *v->progress, install = false;
    const Color accent = ui_colors(ui)->accent;
    ui_banner(ui, accent, accent,
              is_installing ? v->progress
                            : ui_fmt(ui, "Update available: %s (current v%s)", u->tag, u->current),
              ui_fmt(ui, "%s installation", install_label(u->kind)));
    if (update_installs_itself(u))
        install = ui_button(ui, "update-now", "Update now", BUTTON_PRIMARY, is_installing);
    else if (ui_button(ui, "update-download", "Download", BUTTON_PRIMARY, false))
        open_url(u->release_url);
    if (ui_button(ui, "update-notes", "Notes", BUTTON_NORMAL, false)) open_url(u->release_url);
    bool dismiss = ui_button(ui, "update-dismiss", "Dismiss", BUTTON_NORMAL, is_installing);
    ui_end(ui);
    if (install) update_install(v);
    if (dismiss) update_dismiss(v);
}

static const char *version_text(Ui *ui, const UpdateView *v) {
    const UpdateInfo *u = &v->info;
    if (*v->progress) return v->progress;
    if (v->is_checking) return "Checking…";
    if (!v->is_known) return "Current version v" ASUSDISPLAY_VERSION;
    if (!u->available) return ui_fmt(ui, "Up to date (v%s)", u->current);
    return ui_fmt(ui, "v%s available (%s)", u->latest, install_label(u->kind));
}

// True when it is to be installed.
static bool new_version_button(Ui *ui, const UpdateInfo *u, bool is_installing) {
    if (update_installs_itself(u))
        return ui_button(ui, "update-settings-apply", ui_fmt(ui, "Update to %s", u->tag),
                         BUTTON_PRIMARY, is_installing);
    if (ui_button(ui, "update-settings-open", "Open release", BUTTON_PRIMARY, false))
        open_url(u->release_url);
    return false;
}

void new_version_row(Ui *ui, UpdateView *v) {
    bool is_installing = *v->progress, install = false;
    ui_row(ui, "App updates", hint(version_text(ui, v)));
    ui_hbox(ui, 6);
    bool check = ui_button(ui, "update-check-now", "Check now", BUTTON_NORMAL,
                           v->is_checking || is_installing);
    if (v->is_known && v->info.available) install = new_version_button(ui, &v->info, is_installing);
    ui_end(ui);
    ui_end(ui);
    if (check) update_ask(v);
    if (install) update_install(v);
}
