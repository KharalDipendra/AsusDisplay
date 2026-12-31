// ProArt: factory report, colour profiles, the CaliContrO dial. ZenScreen: battery and power over
// USB-C.
#include "pages.h"
#include "base/file.h"
#include "base/text.h"
#include <stdlib.h>

enum { MOST_ICC_NAMES = 8 };

// ---- factory report

static void report_card(Ui *ui, App *a) {
    const Palette *palette = ui_colors(ui);
    const AppMonitor *m = app_monitor(a);
    const ColorReport *r = m ? m->report : NULL;
    ui_card(ui, "Factory Color Report");
    if (ui_button_row(
            ui, "cr-fetch", "Factory Calibration Report",
            hint(
                "Fetches factory delta-E, gamut coverage & gamma measurements by monitor serial number."),
            "Fetch Report", BUTTON_PRIMARY, !m || !m->serial))
        app_fetch_color_report(a);
    if (r) {
        if (ui_button_row(ui, "cr-export", ui_fmt(ui, "%s (%s)", r->model, r->serial),
                          hint(ui_fmt(ui, "Date: %s · Meter: %s", r->date, r->color_meter)),
                          "Save HTML Report…", BUTTON_NORMAL, false))
            files_ask(FILES_SAVE_REPORT, r->serial,
                      ui_fmt(ui, "%s_%s_report.html", r->model, r->serial));
        ui_value_row(ui, "sRGB Gamut Coverage", hint(r->gamut_pass ? "Passed (>99%)" : "Below 99%"),
                     ui_fmt(ui, "%.2f%%", r->srgb_coverage), palette->foam);
        ui_value_row(ui, "Delta-E Color Accuracy",
                     hint(ui_fmt(ui, "%zu patches measured", r->delta_e_count)),
                     ui_fmt(ui, "Avg %.2f / Max %.2f", r->delta_e_avg, r->delta_e_max),
                     palette->text);
        ui_value_row(ui, "White Point & Gamma",
                     hint(ui_fmt(ui, "CCT pass: %s · Gamma pass: %s",
                                 r->cct_pass ? "true" : "false", r->gamma_pass ? "true" : "false")),
                     ui_fmt(ui, "%u K · Gamma %.2f", r->srgb_cct, r->srgb_gamma), palette->text);
    }
    ui_end(ui);
}

// ---- colour profiles

static const char *icc_text(Ui *ui, const App *a) {
    const char *names = "";
    size_t count = 0;
    for (size_t i = 0; i < a->icc_count && count < MOST_ICC_NAMES; i++) {
        const char *name = path_name(a->icc_profiles[i]);
        if (!str_findi(name, "ASUS")) continue;
        names = ui_fmt(ui, "%s%s%s", names, count++ ? ", " : "", name);
    }
    return count ? ui_fmt(ui, "ASUS profiles: %s", names)
                 : ui_fmt(ui, "%zu system ICC/ICM profiles installed", a->icc_count);
}

static void icc_card(Ui *ui, App *a) {
#ifdef _WIN32
    const char *about = "Launches installed ASUS ProArt Calibration or ProArtCaliContrO utility.";
    bool available = true;
#else
    const char *about =
        "External ASUS calibration binary is Windows-only; use DisplayCAL on Linux.";
    bool available = false;
#endif
    ui_card(ui, "ICC Profiles & Calibration");
    ui_row(ui, "Install Color Profile (.icc / .icm)", hint(icc_text(ui, a)));
    ui_hbox(ui, 6);
    bool refresh = ui_button(ui, "icc-refresh", "Refresh", BUTTON_NORMAL, false);
    if (ui_button(ui, "icc-install", "Install Profile…", BUTTON_NORMAL, false))
        files_ask(FILES_INSTALL_ICC, NULL, NULL);
    ui_end(ui);
    ui_end(ui);
    if (ui_button_row(ui, "proart-cal", "Hardware Calibration Tool", hint(about),
                      "Launch Calibration", BUTTON_NORMAL, !available))
        app_launch_calibration(a);
    ui_end(ui);
    if (refresh) app_refresh_icc(a);
}

// ---- dial

static void dial_card(Ui *ui, App *a) {
    static const DialMode modes[] = {DIAL_OSD, DIAL_ASUS, DIAL_MICROSOFT, DIAL_CALIBRATION};
    const DialInfo *d = &a->dial;
    const char *about = "Not detected (connect via USB to configure).";
    if (a->has_dial)
        about = ui_fmt(ui, "Connected · FW %s · UUID %s", d->has_firmware ? d->firmware : "?",
                       d->has_uuid ? d->uuid : "?");
    ui_card(ui, "ProArt CaliContrO MCA02");
    if (ui_button_row(ui, "dial-refresh", "CaliContrO MCA02 Dial", hint(about), "Refresh",
                      BUTTON_NORMAL, false))
        app_refresh_dial(a);
    if (a->has_dial) {
        Option options[COUNT(modes)];
        for (size_t i = 0; i < COUNT(modes); i++)
            options[i] = (Option){(int)modes[i], dial_mode_label(modes[i])};
        int mode = (int)d->mode;
        bool vibration = d->vibration;
        if (ui_segmented_row(
                ui, "dial-mode", "Dial Operating Mode",
                hint(
                    "Monitor OSD mode routes the dial wheel and 5-way stick directly to the monitor menu."),
                OPTIONS(options), &mode, false))
            app_dial_mode(a, (DialMode)mode);
        if (ui_switch_row(ui, "dial-vib", "Haptic Vibration", NO_HINT, &vibration, false))
            app_dial_vibration(a, vibration);
    }
    ui_end(ui);
}

void proart_page(Ui *ui, App *a) {
    report_card(ui, a);
    icc_card(ui, a);
    dial_card(ui, a);
}

// ---- ZenScreen

static const char *text_or_dash(const FeatureState *f) {
    return f ? f->text : "–";
}

static void power_card(Ui *ui, App *a) {
    const Palette *palette = ui_colors(ui);
    const FeatureState *in = app_feature(a, "pd-in");
    const Hint about = hint("Live negotiated charging wattage (0 = paused).");
    ui_card(ui, "ZenScreen Power Status");
    ui_value_row(ui, "Monitor Battery Level", hint("Reported directly by ZenScreen."),
                 text_or_dash(app_feature(a, "battery")), palette->foam);
    if (feature_usable(in) && in->max > 0) {
        int value = in->current;
        if (ui_slider_row(ui, "zs-pdin", "USB-C Power Delivery Input", about, &value, in->max,
                          feature_has_scaled_text(in) ? in->text : NULL, false))
            app_set_number(a, "pd-in", (u16)value);
    } else {
        ui_value_row(ui, "USB-C Power Delivery Input", about, text_or_dash(in), palette->subtle);
    }
    ui_value_row(ui, "USB-C Power Delivery Output", NO_HINT, text_or_dash(app_feature(a, "pd-out")),
                 palette->subtle);
    ui_end(ui);
}

static bool threshold_row(Ui *ui, const char *id, const char *label, u8 *percent, bool disabled) {
    static const Option options[] = {
        {10, "10%"}, {20, "20%"}, {30, "30%"}, {40, "40%"}, {60, "60%"}};
    int value = *percent;
    bool picked = ui_segmented_row(ui, id, label, NO_HINT, OPTIONS(options), &value, disabled);
    *percent = (u8)value;
    return picked;
}

static void battery_card(Ui *ui, App *a) {
    ZenConfig *c = &a->zenscreen;
    bool changed = false;
    ui_card(ui, "Portable Power Automation");
    changed |= ui_switch_row(
        ui, "zs-batt-mode", "Battery Saving Mode",
        hint("Caps monitor brightness at 50% while discharging below the threshold."),
        &c->battery_mode, false);
    changed |= threshold_row(ui, "zs-batt-thresh", "Battery Saving Threshold",
                             &c->battery_threshold, !c->battery_mode);
    changed |= ui_switch_row(
        ui, "zs-opt-charge", "Optimized Battery Charging",
        hint("Automatically pauses USB-PD charging at >= 81% and resumes at <= 70%."),
        &c->optimized_charging, false);
    changed |= ui_switch_row(
        ui, "zs-balanced", "Balanced Laptop Battery",
        hint("Scales monitor USB-PD power draw automatically based on host laptop battery state."),
        &c->balanced_laptop_battery, false);
    changed |= ui_switch_row(
        ui, "zs-stop-pd", "Stop Power Delivery Output",
        hint("Turns off reverse USB-PD charging when monitor battery drops below the threshold."),
        &c->stop_pd_out, false);
    changed |= threshold_row(ui, "zs-pd-thresh", "Stop PD-Out Threshold", &c->stop_pd_out_threshold,
                             !c->stop_pd_out);
    ui_end(ui);
    if (changed) app_zenscreen_changed(a);
}

void zenscreen_page(Ui *ui, App *a) {
    power_card(ui, a);
    battery_card(ui, a);
}
