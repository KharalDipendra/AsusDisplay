// ProArt: factory report, colour profiles, the CaliContrO dial. ZenScreen: battery and power over
// USB-C.
#include "pages.h"
#include "base/file.h"
#include "base/text.h"
#include <stdlib.h>

enum { MOST_ICC_NAMES = 8 };

// ---- factory report

static void report_card(App *a) {
    const AppMonitor *m = app_monitor(a);
    const ColorReport *r = m ? m->report : NULL;
    ui_card("Factory Color Report");
    if (ui_button_row(
            "cr-fetch", "Factory Calibration Report",
            hint(
                "Fetches factory delta-E, gamut coverage & gamma measurements by monitor serial number."),
            "Fetch Report", BUTTON_PRIMARY, !m || !m->serial))
        app_fetch_color_report(a);
    if (r) {
        if (ui_button_row("cr-export", ui_fmt("%s (%s)", r->model, r->serial),
                          hint(ui_fmt("Date: %s · Meter: %s", r->date, r->color_meter)),
                          "Save HTML Report…", BUTTON_NORMAL, false))
            files_ask(FILES_SAVE_REPORT, r->serial,
                      ui_fmt("%s_%s_report.html", r->model, r->serial));
        ui_value_row("sRGB Gamut Coverage", hint(r->gamut_pass ? "Passed (>99%)" : "Below 99%"),
                     ui_fmt("%.2f%%", r->srgb_coverage), palette->foam);
        ui_value_row("Delta-E Color Accuracy",
                     hint(ui_fmt("%zu patches measured", r->delta_e_count)),
                     ui_fmt("Avg %.2f / Max %.2f", r->delta_e_avg, r->delta_e_max), palette->text);
        ui_value_row("White Point & Gamma",
                     hint(ui_fmt("CCT pass: %s · Gamma pass: %s", r->cct_pass ? "true" : "false",
                                 r->gamma_pass ? "true" : "false")),
                     ui_fmt("%u K · Gamma %.2f", r->srgb_cct, r->srgb_gamma), palette->text);
    }
    ui_end();
}

// ---- colour profiles

static const char *icc_text(const App *a) {
    const char *names = "";
    size_t count = 0;
    for (size_t i = 0; i < a->icc_count && count < MOST_ICC_NAMES; i++) {
        const char *name = path_name(a->icc_profiles[i]);
        if (!str_findi(name, "ASUS")) continue;
        names = ui_fmt("%s%s%s", names, count++ ? ", " : "", name);
    }
    return count ? ui_fmt("ASUS profiles: %s", names)
                 : ui_fmt("%zu system ICC/ICM profiles installed", a->icc_count);
}

static void icc_card(App *a) {
#ifdef _WIN32
    const char *about = "Launches installed ASUS ProArt Calibration or ProArtCaliContrO utility.";
    bool available = true;
#else
    const char *about =
        "External ASUS calibration binary is Windows-only; use DisplayCAL on Linux.";
    bool available = false;
#endif
    ui_card("ICC Profiles & Calibration");
    ui_row("Install Color Profile (.icc / .icm)", hint(icc_text(a)));
    ui_hbox(6);
    bool refresh = ui_button("icc-refresh", "Refresh", BUTTON_NORMAL, false);
    if (ui_button("icc-install", "Install Profile…", BUTTON_NORMAL, false))
        files_ask(FILES_INSTALL_ICC, NULL, NULL);
    ui_end();
    ui_end();
    if (ui_button_row("proart-cal", "Hardware Calibration Tool", hint(about), "Launch Calibration",
                      BUTTON_NORMAL, !available))
        app_launch_calibration(a);
    ui_end();
    if (refresh) app_refresh_icc(a);
}

// ---- dial

static void dial_card(App *a) {
    static const DialMode modes[] = {DIAL_OSD, DIAL_ASUS, DIAL_MICROSOFT, DIAL_CALIBRATION};
    const DialInfo *d = &a->dial;
    const char *about = "Not detected (connect via USB to configure).";
    if (a->has_dial)
        about = ui_fmt("Connected · FW %s · UUID %s", d->has_firmware ? d->firmware : "?",
                       d->has_uuid ? d->uuid : "?");
    ui_card("ProArt CaliContrO MCA02");
    if (ui_button_row("dial-refresh", "CaliContrO MCA02 Dial", hint(about), "Refresh",
                      BUTTON_NORMAL, false))
        app_refresh_dial(a);
    if (a->has_dial) {
        Option options[COUNT(modes)];
        for (size_t i = 0; i < COUNT(modes); i++)
            options[i] = (Option){ui_fmt("%d", modes[i]), dial_mode_label(modes[i])};
        int pick = ui_segmented_row(
            "dial-mode", "Dial Operating Mode",
            hint(
                "Monitor OSD mode routes the dial wheel and 5-way stick directly to the monitor menu."),
            options, COUNT(options), ui_fmt("%d", d->mode), false);
        if (pick >= 0) app_dial_mode(a, modes[pick]);
        if (ui_switch_row("dial-vib", "Haptic Vibration", NO_HINT, d->vibration, false))
            app_dial_vibration(a, !d->vibration);
    }
    ui_end();
}

void proart_page(App *a) {
    report_card(a);
    icc_card(a);
    dial_card(a);
}

// ---- ZenScreen

static const char *text_or_dash(const FeatureState *f) {
    return f ? f->text : "–";
}

static void power_card(App *a) {
    const FeatureState *in = app_feature(a, "pd-in");
    const Hint about = hint("Live negotiated charging wattage (0 = paused).");
    ui_card("ZenScreen Power Status");
    ui_value_row("Monitor Battery Level", hint("Reported directly by ZenScreen."),
                 text_or_dash(app_feature(a, "battery")), palette->foam);
    if (feature_usable(in) && in->max > 0) {
        int value = ui_slider_row("zs-pdin", "USB-C Power Delivery Input", about, in->current,
                                  in->max, feature_has_scaled_text(in) ? in->text : NULL, false);
        if (value >= 0) app_set_number(a, "pd-in", (u16)value);
    } else {
        ui_value_row("USB-C Power Delivery Input", about, text_or_dash(in), palette->subtle);
    }
    ui_value_row("USB-C Power Delivery Output", NO_HINT, text_or_dash(app_feature(a, "pd-out")),
                 palette->subtle);
    ui_end();
}

static bool threshold_row(const char *id, const char *label, u8 *percent, bool disabled) {
    static const Option options[] = {
        {"10", "10%"}, {"20", "20%"}, {"30", "30%"}, {"40", "40%"}, {"60", "60%"}};
    int pick = ui_segmented_row(id, label, NO_HINT, options, COUNT(options), ui_fmt("%u", *percent),
                                disabled);
    if (pick < 0) return false;
    *percent = (u8)atoi(options[pick].value);
    return true;
}

static void battery_card(App *a) {
    ZenConfig *c = &a->zenscreen;
    bool changed = false;
    ui_card("Portable Power Automation");
    changed |= ui_flip_row(
        "zs-batt-mode", "Battery Saving Mode",
        hint("Caps monitor brightness at 50% while discharging below the threshold."),
        &c->battery_mode, false);
    changed |= threshold_row("zs-batt-thresh", "Battery Saving Threshold", &c->battery_threshold,
                             !c->battery_mode);
    changed |= ui_flip_row(
        "zs-opt-charge", "Optimized Battery Charging",
        hint("Automatically pauses USB-PD charging at >= 81% and resumes at <= 70%."),
        &c->optimized_charging, false);
    changed |= ui_flip_row(
        "zs-balanced", "Balanced Laptop Battery",
        hint("Scales monitor USB-PD power draw automatically based on host laptop battery state."),
        &c->balanced_laptop_battery, false);
    changed |= ui_flip_row(
        "zs-stop-pd", "Stop Power Delivery Output",
        hint("Turns off reverse USB-PD charging when monitor battery drops below the threshold."),
        &c->stop_pd_out, false);
    changed |= threshold_row("zs-pd-thresh", "Stop PD-Out Threshold", &c->stop_pd_out_threshold,
                             !c->stop_pd_out);
    ui_end();
    if (changed) app_zenscreen_changed(a);
}

void zenscreen_page(App *a) {
    power_card(a);
    battery_card(a);
}
