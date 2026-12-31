// The factory calibration report ASUS keeps for ProArt monitors, and the gamut arithmetic shown with it.
#pragma once
#include "../base/json.h"

typedef struct { double x, y; } Point;
typedef struct {
    const char *model, *serial, *date, *color_meter;
    double srgb_gamma, sdr_gamma, srgb_coverage, delta_e_avg, delta_e_max;
    u32 srgb_cct;
    Point primaries[3];
    double *delta_e;
    u32 *gray_cct;
    size_t delta_e_count, gray_cct_count;
    bool gamut_pass, cct_pass, gamma_pass;
} ColorReport;

extern const Point SRGB_PRIMARIES[3];
Point xyz_to_xy(double x, double y, double z);
double polygon_area(const Point *p, size_t n);
double gamut_coverage(const Point *standard, size_t standard_count, const Point *sample, size_t sample_count);
bool color_report_parse(Arena *a, const char *json, ColorReport *out, Err *err);
bool color_report_fetch(Arena *a, const char *serial, ColorReport *out, Err *err);
Json *color_report_json(Arena *a, const ColorReport *r);
char *color_report_html(Arena *a, const ColorReport *r);
bool color_report_save(const ColorReport *r, const char *path, Err *err);
