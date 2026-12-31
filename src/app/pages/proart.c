// The ProArt & Dial page: the factory's colour report, colour profiles and the CaliContrO dial.
#include "pages.h"
#include "this_system.h"
#include "base/file.h"
#include "base/text.h"

// ---- factory report

static void report_rows(Ui *ui, const ColorReport *r, FileErrand *errand) {
    const Palette *palette = ui_colors(ui);
    if (ui_button_row(ui, "cr-export", ui_fmt(ui, "%s (%s)", r->model, r->serial),
                      hint(ui_fmt(ui, "Date: %s · Meter: %s", r->date, r->color_meter)),
                      "Save HTML Report…", BUTTON_NORMAL, false))
        pick_file_for_report(errand, r);
    ui_value_row(ui, "sRGB Gamut Coverage", hint(r->gamut_pass ? "Passed (>99%)" : "Below 99%"),
                 ui_fmt(ui, "%.2f%%", r->srgb_coverage), palette->foam);
    ui_value_row(ui, "Delta-E Color Accuracy",
                 hint(ui_fmt(ui, "%zu patches measured", r->delta_e_count)),
                 ui_fmt(ui, "Avg %.2f / Max %.2f", r->delta_e_avg, r->delta_e_max), palette->text);
    ui_value_row(ui, "White Point & Gamma",
                 hint(ui_fmt(ui, "CCT pass: %s · Gamma pass: %s", r->cct_pass ? "true" : "false",
                             r->gamma_pass ? "true" : "false")),
                 ui_fmt(ui, "%u K · Gamma %.2f", r->srgb_cct, r->srgb_gamma), palette->text);
}

static void report_card(Ui *ui, const MonitorsView *v, FileErrand *errand) {
    const MonitorView *m = monitors_active(v);
    ui_card(ui, "Factory Color Report");
    bool fetch = ui_button_row(ui, "cr-fetch", "Factory Calibration Report",
                               hint("Fetches factory delta-E, gamut coverage & gamma "
                                    "measurements by monitor serial number."),
                               "Fetch Report", BUTTON_PRIMARY, !m || !m->info.serial);
    if (m && m->report) report_rows(ui, m->report, errand);
    ui_end(ui);
    if (fetch) monitors_ask(v, REQUEST_COLOR_REPORT);
}

// ---- colour profiles

enum { PROFILE_NAMES_MAX = 8 };

static const char *color_profiles_text(Ui *ui, const ComputerView *v) {
    const char *names = "";
    size_t count = 0;
    for (size_t i = 0; i < v->color_profile_count && count < PROFILE_NAMES_MAX; i++) {
        const char *name = path_name(v->color_profiles[i]);
        if (!str_findi(name, "ASUS")) continue;
        names = ui_fmt(ui, "%s%s%s", names, count++ ? ", " : "", name);
    }
    return count ? ui_fmt(ui, "ASUS profiles: %s", names)
                 : ui_fmt(ui, "%zu system ICC/ICM profiles installed", v->color_profile_count);
}

static void color_profiles_card(Ui *ui, const App *a, FileErrand *errand) {
    ui_card(ui, "ICC Profiles & Calibration");
    ui_row(ui, "Install Color Profile (.icc / .icm)", hint(color_profiles_text(ui, &a->computer)));
    ui_hbox(ui, 6);
    bool refresh = ui_button(ui, "icc-refresh", "Refresh", BUTTON_NORMAL, false);
    if (ui_button(ui, "icc-install", "Install Profile…", BUTTON_NORMAL, false))
        pick_color_profile(errand);
    ui_end(ui);
    ui_end(ui);
    if (ui_button_row(ui, "proart-cal", "Hardware Calibration Tool", hint(THIS_SYSTEM.calibration),
                      "Launch Calibration", BUTTON_NORMAL, !THIS_SYSTEM.has_calibration))
        monitors_ask(&a->monitors, REQUEST_CALIBRATE);
    ui_end(ui);
    if (refresh) computer_list_color_profiles();
}

// ---- dial

static void dial_rows(Ui *ui, const DialInfo *dial) {
    static const DialMode MODES[] = {DIAL_OSD, DIAL_ASUS, DIAL_MICROSOFT, DIAL_CALIBRATION};
    Option options[COUNT(MODES)];
    for (size_t i = 0; i < COUNT(MODES); i++)
        options[i] = (Option){(int)MODES[i], dial_mode_label(MODES[i])};
    int mode = (int)dial->mode;
    bool vibration = dial->vibration;
    bool picked = ui_segmented_row(ui, "dial-mode", "Dial Operating Mode",
                                   hint("Monitor OSD mode routes the dial wheel and 5-way stick "
                                        "directly to the monitor menu."),
                                   OPTIONS(options), &mode, false);
    bool switched = ui_switch_row(ui, "dial-vib", "Haptic Vibration", NO_HINT, &vibration, false);
    if (picked) dial_choose_mode((DialMode)mode);
    if (switched) dial_choose_vibration(vibration);
}

static void dial_card(Ui *ui, const DialInfo *dial) {
    const char *about = "Not detected (connect via USB to configure).";
    if (dial)
        about = ui_fmt(ui, "Connected · FW %s · UUID %s", dial->has_firmware ? dial->firmware : "?",
                       dial->has_uuid ? dial->uuid : "?");
    ui_card(ui, "ProArt CaliContrO MCA02");
    bool refresh = ui_button_row(ui, "dial-refresh", "CaliContrO MCA02 Dial", hint(about),
                                 "Refresh", BUTTON_NORMAL, false);
    if (dial) dial_rows(ui, dial);
    ui_end(ui);
    if (refresh) dial_find_again();
}

void proart_page(Ui *ui, const App *a, FileErrand *errand) {
    report_card(ui, &a->monitors, errand);
    color_profiles_card(ui, a, errand);
    dial_card(ui, a->dial.info);
}
