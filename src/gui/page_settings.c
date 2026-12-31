// The app's own settings.
#include <stdlib.h>
#include "pages.h"
#include "window.h"
#include "../version.h"

bool update_installs_itself(const UpdateInfo *u) { return u->kind != INSTALL_PACKAGE_MANAGER && u->asset_url; }

static void appearance_card(App *a) {
    Option themes[THEME_COUNT], texts[TEXT_RENDERING_COUNT], languages[LANGUAGE_COUNT];
    for (int i = 0; i < THEME_COUNT; i++) themes[i] = (Option){theme_id((Theme)i), theme_label((Theme)i)};
    for (int i = 0; i < TEXT_RENDERING_COUNT; i++) texts[i] = (Option){text_rendering_id((TextRendering)i), text_rendering_label((TextRendering)i)};
    for (int i = 0; i < LANGUAGE_COUNT; i++) languages[i] = (Option){language_id((Language)i), language_label((Language)i)};
    Settings *s = &a->settings;
    ui_card("Appearance & Language");
    int theme = ui_segmented_row("app-theme", "App Theme", hint("Auto matches ROG, ProArt, or Standard to the active monitor."), themes,
                                 THEME_COUNT, theme_id(s->theme), false);
    int text = ui_segmented_row("text-rendering", "Text Rendering",
                                hint("Smooth avoids color fringing on OLED and dark themes; ClearType uses LCD subpixels."), texts,
                                TEXT_RENDERING_COUNT, text_rendering_id(s->text_rendering), false);
    int language = ui_dropdown_row("ui-lang-menu", "Language", hint("UI display language across navigation and settings."), languages,
                                   LANGUAGE_COUNT, language_id(s->language), false, NULL);
    bool sync = ui_switch_row("sync-osd-lang", "Sync Monitor OSD Language",
                              hint("Updates the monitor's own OSD menu language when changing app language."), s->sync_osd_language, false);
    ui_end();
    if (theme >= 0) s->theme = (Theme)theme;
    if (text >= 0) s->text_rendering = (TextRendering)text;
    if (sync) s->sync_osd_language = !s->sync_osd_language;
    if (theme >= 0 || text >= 0 || sync) app_settings_changed(a);
    if (language >= 0) app_set_language(a, (Language)language);
}

static void behavior_card(App *a) {
    static const Option minutes[] = {{"0", "Off"}, {"5", "5m"}, {"10", "10m"}, {"15", "15m"}, {"30", "30m"}};
    Settings *s = &a->settings;
    bool dims = s->idle_dim_minutes != 0;
    ui_card("Behavior & Power");
    if (ui_switch_row("autostart", "Launch at login", hint("Starts AsusDisplay in the system tray when you sign in."), a->autostart, false))
        app_set_autostart(a, !a->autostart);
    bool sync = ui_switch_row("sync-brightness", "Sync brightness across monitors",
                              hint("Adjusts all monitors together while keeping each monitor's brightness offset."), s->sync_brightness, false);
    int idle = ui_segmented_row("idle-dim", "Idle dimming (OLED)",
                                hint("Dims screens when away without triggering display sleep, then restores on input."), minutes, COUNT(minutes),
                                ui_fmt("%u", s->idle_dim_minutes), false);
    int level = ui_slider_row("idle-dim-level", "Idle dim target brightness",
                              hint(dims ? "Brightness level applied while idle." : "Enable idle dimming above to adjust target brightness."),
                              s->idle_dim_level, 50, ui_fmt("%u%%", s->idle_dim_level), !dims);
    ui_end();
    if (sync) s->sync_brightness = !s->sync_brightness;
    if (idle >= 0) s->idle_dim_minutes = (u16)atoi(minutes[idle].value);
    if (level >= 0) s->idle_dim_level = (u16)level;
    if (sync || idle >= 0 || level >= 0) app_settings_changed(a);
}

// ---------------------------------------------------------------- updates and diagnostics

static const char *without_v(const char *version) { return *version == 'v' ? version + 1 : version; }

static const char *update_text(const App *a) {
    const UpdateInfo *u = &a->update;
    if (*a->update_applying) return a->update_applying;
    if (a->update_checking) return "Checking…";
    if (!a->has_update) return "Current version v" ASUSDISPLAY_VERSION;
    if (!u->available) return ui_fmt("Up to date (v%s)", without_v(u->current));
    return ui_fmt("v%s available (%s)", without_v(u->latest), install_label(u->kind));
}

static void update_row(App *a) {
    const UpdateInfo *u = &a->update;
    bool applying = *a->update_applying != 0;
    ui_row("App updates", hint(update_text(a)));
    ui_hbox(6);
    if (ui_button("update-check-now", "Check now", BUTTON_NORMAL, a->update_checking || applying)) app_check_update(a);
    if (a->has_update && u->available) {
        if (!update_installs_itself(u)) {
            if (ui_button("update-settings-open", "Open release", BUTTON_PRIMARY, false)) open_url(u->release_url);
        } else if (ui_button("update-settings-apply", ui_fmt("Update to %s", u->tag), BUTTON_PRIMARY, applying)) {
            app_apply_update(a);
        }
    }
    ui_end();
    ui_end();
}

static void advanced_card(App *a) {
    static const Option polls[] = {{"1000", "1s"}, {"2000", "2s"}, {"3000", "3s"}, {"5000", "5s"}};
    static const Option timings[] = {{"1.0", "1×"}, {"1.5", "1.5×"}, {"2.0", "2×"}, {"3.0", "3×"}};
    static const double multipliers[COUNT(timings)] = {1, 1.5, 2, 3};
    Settings *s = &a->settings;
    ui_card("Advanced & Diagnostics");
    int poll = ui_segmented_row("appsync-poll-ms", "AppSync poll interval", hint("How often AsusDisplay checks which app is in front."), polls,
                                COUNT(polls), ui_fmt("%llu", (unsigned long long)s->appsync_poll_ms), false);
    int timing = ui_segmented_row("sleep-mult", "DDC/CI timing", hint("Raise this if your monitor occasionally drops reads or writes."), timings,
                                  COUNT(timings), ui_fmt("%.1f", s->sleep_multiplier), false);
    if (ui_button_row("report", "Support report", hint("Copies this monitor's details so you can paste them into a bug report."), "Copy report",
                      BUTTON_NORMAL, !a->monitor_count)) app_support_report(a);
    bool check = ui_switch_row("auto-check-updates", "Check for updates automatically",
                               hint("Checks GitHub Releases in the background on startup and every 6 hours."), s->auto_check_updates, false);
    update_row(a);
    if (ui_button_row("github", "AsusDisplay " ASUSDISPLAY_VERSION, hint("Free and open source. A star on GitHub helps other people find it."),
                      "Open GitHub", BUTTON_PRIMARY, false)) open_url("https://github.com/KharalDipendra/AsusDisplay");
    if (ui_button_row("quit", "Quit AsusDisplay", hint("Closing the window keeps it running in the tray. This stops it."), "Quit", BUTTON_NORMAL,
                      false)) app_request_quit(a);
    ui_end();
    if (poll >= 0) s->appsync_poll_ms = (u64)atoi(polls[poll].value);
    if (timing >= 0) s->sleep_multiplier = multipliers[timing];
    if (check) s->auto_check_updates = !s->auto_check_updates;
    if (poll >= 0 || timing >= 0 || check) app_settings_changed(a);
}

void settings_page(App *a) {
    appearance_card(a);
    behavior_card(a);
    advanced_card(a);
}
