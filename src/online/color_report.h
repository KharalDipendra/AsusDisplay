// The factory calibration report ASUS keeps on its server for ProArt monitors.
#pragma once
#include "base/json.h"
#include "gamut.h"

typedef struct {
    const char *model, *serial, *date, *color_meter;
    double srgb_gamma, sdr_gamma;
    // In percent.
    double srgb_coverage;
    // Of the white of sRGB, in kelvin.
    u32 srgb_cct;
    Point primaries[3];

    // One value for each colour patch.
    double *delta_e;
    size_t delta_e_count;
    double delta_e_avg, delta_e_max;
    // One value for each step from black to white, in kelvin.
    u32 *gray_cct;
    size_t gray_cct_count;

    bool gamut_pass, cct_pass, gamma_pass;
} ColorReport;

// Needs the key for the server that the user has set or saved.
bool color_report_fetch(Arena *a, const char *serial, ColorReport *out, Err *err);
// `answer` is what the server sends.
bool color_report_parse(Arena *a, const char *answer, ColorReport *out, Err *err);

Json *color_report_json(Arena *a, const ColorReport *r);
// A page to look at in the browser or to print (color_report_page.c).
char *color_report_html(Arena *a, const ColorReport *r);
bool color_report_save(const ColorReport *r, const char *path, Err *err);
