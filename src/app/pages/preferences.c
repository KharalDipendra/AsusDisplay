// The Settings page: the app's own preferences.
#include "pages.h"
#include "desktop/links.h"
#include "version.h"
#include <math.h>

#define HOME_PAGE "https://github.com/KharalDipendra/AsusDisplay"

static void appearance_card(Ui *ui, App *a) {
    Preferences new = a->preferences;
    Option themes[THEME_COUNT], texts[TEXT_RENDERING_COUNT], languages[LANGUAGE_COUNT];
    for (int i = 0; i < THEME_COUNT; i++)
        themes[i] = (Option){i, theme_label((Theme)i)};
    for (int i = 0; i < TEXT_RENDERING_COUNT; i++)
        texts[i] = (Option){i, text_rendering_label((TextRendering)i)};
    for (int i = 0; i < LANGUAGE_COUNT; i++)
        languages[i] = (Option){i, language_label((Language)i)};
    int theme = (int)new.theme, text = (int)new.text_rendering, language = (int)new.language;
    ui_card(ui, "Appearance & Language");
    bool changed = ui_segmented_row(
        ui, "app-theme", "App Theme",
        hint("Auto matches ROG, ProArt, or Standard to the active monitor."), OPTIONS(themes),
        &theme, false);
    changed |= ui_segmented_row(ui, "text-rendering", "Text Rendering",
                                hint("Smooth avoids color fringing on OLED and dark themes; "
                                     "ClearType uses LCD subpixels."),
                                OPTIONS(texts), &text, false);
    bool spoken = ui_dropdown_row(ui, "ui-lang-menu", "Language",
                                  hint("UI display language across navigation and settings."),
                                  OPTIONS(languages), &language, NULL, false);
    changed |= ui_switch_row(
        ui, "sync-osd-lang", "Sync Monitor OSD Language",
        hint("Updates the monitor's own OSD menu language when changing app language."),
        &new.sync_osd_language, false);
    ui_end(ui);
    new.theme = (Theme)theme;
    new.text_rendering = (TextRendering)text;
    if (changed) app_set_preferences(a, &new);
    if (spoken) app_set_language(a, (Language)language);
}

// ---- behaviour

static bool idle_dimming_rows(Ui *ui, Preferences *p) {
    static const Option MINUTES[] = {{0, "Off"}, {5, "5m"}, {10, "10m"}, {15, "15m"}, {30, "30m"}};
    int minutes = p->idle_dim_minutes, level = p->idle_dim_level;
    bool dims = minutes != 0;
    bool changed = ui_segmented_row(ui, "idle-dim", "Idle dimming (OLED)",
                                    hint("Dims screens when away without triggering display sleep, "
                                         "then restores on input."),
                                    OPTIONS(MINUTES), &minutes, false);
    changed |= ui_slider_row(ui, "idle-dim-level", "Idle dim target brightness",
                             hint(dims ? "Brightness level applied while idle."
                                       : "Enable idle dimming above to adjust target brightness."),
                             &level, 50, ui_fmt(ui, "%u%%", p->idle_dim_level), !dims);
    p->idle_dim_minutes = (u16)minutes;
    p->idle_dim_level = (u16)level;
    return changed;
}

static void behavior_card(Ui *ui, App *a) {
    Preferences new = a->preferences;
    bool at_sign_in = a->computer.starts_at_sign_in;
    ui_card(ui, "Behavior & Power");
    if (ui_switch_row(ui, "autostart", "Launch at login",
                      hint("Starts AsusDisplay in the system tray when you sign in."), &at_sign_in,
                      false))
        app_say(a, computer_start_at_sign_in(&a->computer, at_sign_in));
    bool changed = ui_switch_row(
        ui, "sync-brightness", "Sync brightness across monitors",
        hint("Adjusts all monitors together while keeping each monitor's brightness offset."),
        &new.sync_brightness, false);
    changed |= idle_dimming_rows(ui, &new);
    ui_end(ui);
    if (changed) app_set_preferences(a, &new);
}

// ---- how it works, and what it is

static bool poll_row(Ui *ui, Preferences *p) {
    static const Option POLLS[] = {{1000, "1s"}, {2000, "2s"}, {3000, "3s"}, {5000, "5s"}};
    int poll = (int)p->program_poll_ms;
    bool picked = ui_segmented_row(ui, "program-poll", "AppSync poll interval",
                                   hint("How often AsusDisplay checks which app is in front."),
                                   OPTIONS(POLLS), &poll, false);
    p->program_poll_ms = (u32)poll;
    return picked;
}

static bool timing_row(Ui *ui, Preferences *p) {
    static const Option TIMINGS[] = {{0, "1×"}, {1, "1.5×"}, {2, "2×"}, {3, "3×"}};
    static const double MULTIPLIERS[COUNT(TIMINGS)] = {1, 1.5, 2, 3};
    int timing = -1;
    for (int i = 0; i < (int)COUNT(TIMINGS); i++)
        if (fabs(p->sleep_multiplier - MULTIPLIERS[i]) < 0.05) timing = i;
    bool picked = ui_segmented_row(
        ui, "sleep-mult", "DDC/CI timing",
        hint("Raise this if your monitor occasionally drops reads or writes."), OPTIONS(TIMINGS),
        &timing, false);
    if (picked) p->sleep_multiplier = MULTIPLIERS[timing];
    return picked;
}

static void about_rows(Ui *ui, App *a) {
    if (ui_button_row(ui, "github", "AsusDisplay " ASUSDISPLAY_VERSION,
                      hint("Free and open source. A star on GitHub helps other people find it."),
                      "Open GitHub", BUTTON_PRIMARY, false))
        open_url(HOME_PAGE);
    if (ui_button_row(ui, "quit", "Quit AsusDisplay",
                      hint("Closing the window keeps it running in the tray. This stops it."),
                      "Quit", BUTTON_NORMAL, false))
        app_leave(a);
}

static void advanced_card(Ui *ui, App *a) {
    Preferences new = a->preferences;
    ui_card(ui, "Advanced & Diagnostics");
    bool changed = poll_row(ui, &new);
    changed |= timing_row(ui, &new);
    if (ui_button_row(
            ui, "report", "Support report",
            hint("Copies this monitor's details so you can paste them into a bug report."),
            "Copy report", BUTTON_NORMAL, !a->monitors.count))
        monitors_ask(&a->monitors, REQUEST_DEVICE_REPORT);
    changed |= ui_switch_row(
        ui, "auto-check-updates", "Check for updates automatically",
        hint("Checks GitHub Releases in the background on startup and every 6 hours."),
        &new.auto_check_updates, false);
    new_version_row(ui, &a->update);
    about_rows(ui, a);
    ui_end(ui);
    if (changed) app_set_preferences(a, &new);
}

void preferences_page(Ui *ui, App *a) {
    appearance_card(ui, a);
    behavior_card(ui, a);
    advanced_card(ui, a);
}
