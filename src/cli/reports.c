// Reports about a monitor: for an issue on GitHub, on its firmware, and from the factory.
#include "commands.h"
#include "output.h"
#include "base/console.h"
#include "base/text.h"
#include "online/color_report.h"
#include "online/firmware.h"
#include "remote/report.h"

bool show_report(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    (void)err;
    const char *markdown = device_report(a, m);
    if (!c->json) out_puts(markdown);
    *result = about_monitor(a, m);
    json_set(*result, "markdown", json_new_str(a, markdown));
    return true;
}

// ---- firmware

static void print_firmware(Arena *a, const FirmwareCheck *check, const char *saved) {
    char installed[12], newest[12];
    u16 calibration = check->installed.calibration;
    firmware_label(check->installed.version, installed);
    firmware_label(check->newest.version, newest);
    out_fmt("%s installed: %s (MCU: %s)\n", check->model, installed,
            calibration ? str_fmt(a, "%u", calibration) : "-");
    if (check->up_to_date) {
        out_puts("firmware is up to date\n");
        return;
    }
    out_fmt("update available: %s (%s)\n", newest, check->url);
    if (saved) out_fmt("downloaded firmware to %s\n", saved);
}

bool check_firmware(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    const char *folder = c->firmware_check.folder, *saved = NULL;
    Firmware installed;
    FirmwareCheck check;
    if (!monitor_firmware(m, &installed, err)) return false;
    if (!firmware_check(a, m->model.name, installed, &check, err)) return false;
    if (folder && check.url) {
        saved = firmware_download(a, check.url, folder, err);
        if (!saved) return false;
    }
    if (!c->json) print_firmware(a, &check, saved);
    *result = object_with(a, "result", firmware_json(a, &check));
    json_set(*result, "downloaded", json_new_str(a, saved));
    return true;
}

// ---- colour, as measured in the factory

static void print_color_report(const ColorReport *r) {
    out_fmt("%s (%s) · Date: %s · Meter: %s\n", r->model, r->serial, r->date, r->color_meter);
    out_fmt("sRGB coverage: %.2f%% (%s) · Avg dE: %.2f · Max dE: %.2f · Gamma: %.2f\n",
            r->srgb_coverage, r->gamut_pass ? "pass" : "fail", r->delta_e_avg, r->delta_e_max,
            r->srgb_gamma);
}

bool show_color_report(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    const char *file = c->color_report.file;
    ColorReport report;
    if (!m->has_edid || !m->edid.has_serial || str_empty(m->edid.serial))
        return fail(err, "monitor %s has no EDID serial number", m->model.name);
    if (!color_report_fetch(a, m->edid.serial, &report, err)) return false;
    if (file && !color_report_save(&report, file, err)) return false;
    if (!c->json) {
        print_color_report(&report);
        if (file) out_fmt("saved HTML report to %s\n", file);
    }
    *result = object_with(a, "report", color_report_json(a, &report));
    json_set(*result, "saved_html", json_new_str(a, file));
    return true;
}
