// The app's own settings.
#include "pages.h"
#include "base/types.h"
#include "version.h"
#include <stdlib.h>
#include <math.h>

bool update_installs_itself(const UpdateInfo *u) {
    return u->kind != INSTALL_PACKAGE_MANAGER && u->asset_url;
}

static void appearance_card(Ui *ui, App *a) {
    Option themes[THEME_COUNT], texts[TEXT_RENDERING_COUNT], languages[LANGUAGE_COUNT];
    for (int i = 0; i < THEME_COUNT; i++)
        themes[i] = (Option){i, theme_label((Theme)i)};
    for (int i = 0; i < TEXT_RENDERING_COUNT; i++)
        texts[i] = (Option){i, text_rendering_label((TextRendering)i)};
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        languages[i] = (Option){i, language_label((Language)i)};
    Settings *s = &a->settings;
    int theme = (int)s->theme, text = (int)s->text_rendering, language = (int)s->language;
    ui_card(ui, "Appearance & Language");
    bool changed = ui_segmented_row(
        ui, "app-theme", "App Theme",
        hint("Auto matches ROG, ProArt, or Standard to the active monitor."), OPTIONS(themes),
        &theme, false);
    changed |= ui_segmented_row(
        ui, "text-rendering", "Text Rendering",
        hint("Smooth avoids color fringing on OLED and dark themes; ClearType uses LCD subpixels."),
        OPTIONS(texts), &text, false);
    bool spoken = ui_dropdown_row(ui, "ui-lang-menu", "Language",
                                  hint("UI display language across navigation and settings."),
                                  OPTIONS(languages), &language, NULL, false);
    changed |= ui_switch_row(
        ui, "sync-osd-lang", "Sync Monitor OSD Language",
        hint("Updates the monitor's own OSD menu language when changing app language."),
        &s->sync_osd_language, false);
    ui_end(ui);
    s->theme = (Theme)theme;
    s->text_rendering = (TextRendering)text;
    if (changed) app_settings_changed(a);
    if (spoken) app_set_language(a, (Language)language);
}

static void behavior_card(Ui *ui, App *a) {
    static const Option minutes[] = {{0, "Off"}, {5, "5m"}, {10, "10m"}, {15, "15m"}, {30, "30m"}};
    Settings *s = &a->settings;
    int idle = s->idle_dim_minutes, level = s->idle_dim_level;
    bool dims = idle != 0, at_login = a->autostart;
    ui_card(ui, "Behavior & Power");
    if (ui_switch_row(ui, "autostart", "Launch at login",
                      hint("Starts AsusDisplay in the system tray when you sign in."), &at_login,
                      false))
        app_set_autostart(a, at_login);
    bool changed = ui_switch_row(
        ui, "sync-brightness", "Sync brightness across monitors",
        hint("Adjusts all monitors together while keeping each monitor's brightness offset."),
        &s->sync_brightness, false);
    changed |= ui_segmented_row(
        ui, "idle-dim", "Idle dimming (OLED)",
        hint("Dims screens when away without triggering display sleep, then restores on input."),
        OPTIONS(minutes), &idle, false);
    changed |= ui_slider_row(ui, "idle-dim-level", "Idle dim target brightness",
                             hint(dims ? "Brightness level applied while idle."
                                       : "Enable idle dimming above to adjust target brightness."),
                             &level, 50, ui_fmt(ui, "%u%%", s->idle_dim_level), !dims);
    ui_end(ui);
    if (!changed) return;
    s->idle_dim_minutes = (u16)idle;
    s->idle_dim_level = (u16)level;
    app_settings_changed(a);
}

// ---- updates and diagnostics

const char *without_v(const char *version) {
    return *version == 'v' ? version + 1 : version;
}

static const char *update_text(Ui *ui, const App *a) {
    const UpdateInfo *u = &a->update;
    if (*a->update_applying) return a->update_applying;
    if (a->update_checking) return "Checking…";
    if (!a->has_update) return "Current version v" ASUSDISPLAY_VERSION;
    if (!u->available) return ui_fmt(ui, "Up to date (v%s)", without_v(u->current));
    return ui_fmt(ui, "v%s available (%s)", without_v(u->latest), install_label(u->kind));
}

static void update_row(Ui *ui, App *a) {
    const UpdateInfo *u = &a->update;
    bool applying = *a->update_applying != 0;
    ui_row(ui, "App updates", hint(update_text(ui, a)));
    ui_hbox(ui, 6);
    if (ui_button(ui, "update-check-now", "Check now", BUTTON_NORMAL,
                  a->update_checking || applying))
        app_check_update(a);
    if (a->has_update && u->available) {
        if (!update_installs_itself(u)) {
            if (ui_button(ui, "update-settings-open", "Open release", BUTTON_PRIMARY, false))
                open_url(u->release_url);
        } else if (ui_button(ui, "update-settings-apply", ui_fmt(ui, "Update to %s", u->tag),
                             BUTTON_PRIMARY, applying)) {
            app_apply_update(a);
        }
    }
    ui_end(ui);
    ui_end(ui);
}

static void advanced_card(Ui *ui, App *a) {
    static const Option polls[] = {{1000, "1s"}, {2000, "2s"}, {3000, "3s"}, {5000, "5s"}};
    static const Option timings[] = {{0, "1×"}, {1, "1.5×"}, {2, "2×"}, {3, "3×"}};
    static const double multipliers[COUNT(timings)] = {1, 1.5, 2, 3};
    Settings *s = &a->settings;
    int poll = (int)s->appsync_poll_ms, timing = -1;
    for (int i = 0; i < (int)COUNT(timings); i++)
        if (fabs(s->sleep_multiplier - multipliers[i]) < 0.05) timing = i;
    ui_card(ui, "Advanced & Diagnostics");
    bool changed = ui_segmented_row(ui, "appsync-poll-ms", "AppSync poll interval",
                                    hint("How often AsusDisplay checks which app is in front."),
                                    OPTIONS(polls), &poll, false);
    bool timed = ui_segmented_row(
        ui, "sleep-mult", "DDC/CI timing",
        hint("Raise this if your monitor occasionally drops reads or writes."), OPTIONS(timings),
        &timing, false);
    if (ui_button_row(
            ui, "report", "Support report",
            hint("Copies this monitor's details so you can paste them into a bug report."),
            "Copy report", BUTTON_NORMAL, !a->monitor_count))
        app_support_report(a);
    changed |= ui_switch_row(
        ui, "auto-check-updates", "Check for updates automatically",
        hint("Checks GitHub Releases in the background on startup and every 6 hours."),
        &s->auto_check_updates, false);
    update_row(ui, a);
    if (ui_button_row(ui, "github", "AsusDisplay " ASUSDISPLAY_VERSION,
                      hint("Free and open source. A star on GitHub helps other people find it."),
                      "Open GitHub", BUTTON_PRIMARY, false))
        open_url("https://github.com/KharalDipendra/AsusDisplay");
    if (ui_button_row(ui, "quit", "Quit AsusDisplay",
                      hint("Closing the window keeps it running in the tray. This stops it."),
                      "Quit", BUTTON_NORMAL, false))
        app_request_quit(a);
    ui_end(ui);
    s->appsync_poll_ms = (u64)poll;
    if (timed) s->sleep_multiplier = multipliers[timing];
    if (changed || timed) app_settings_changed(a);
}

void settings_page(Ui *ui, App *a) {
    appearance_card(ui, a);
    behavior_card(ui, a);
    advanced_card(ui, a);
}
