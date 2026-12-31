#include "color_report.h"
#include "base/buf.h"
#include "base/config.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/number.h"
#include "base/text.h"
#include "bus/http.h"
#include <float.h>
#include <math.h>
#include <string.h>

const Point SRGB_PRIMARIES[3] = {{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}};

static double finite_or_zero(double v) {
    return isfinite(v) ? v : 0.0;
}

// ---- gamut arithmetic

Point xyz_to_xy(double x, double y, double z) {
    double sum = x + y + z;
    return isfinite(sum) && sum > DBL_EPSILON ? (Point){x / sum, y / sum} : (Point){0, 0};
}

static bool all_finite(const Point *p, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (!isfinite(p[i].x) || !isfinite(p[i].y)) return false;
    return true;
}

static double signed_area(const Point *p,
                          size_t n) { // positive when the corners run counter-clockwise
    double sum = 0;
    for (size_t i = 0; i < n; i++) {
        Point a = p[i], b = p[i + 1 == n ? 0 : i + 1];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum * 0.5;
}
double polygon_area(const Point *p, size_t n) {
    return n >= 3 && all_finite(p, n) ? finite_or_zero(fabs(signed_area(p, n))) : 0.0;
}

static void copy_counter_clockwise(Point out[3], const Point p[3]) {
    bool reverse = signed_area(p, 3) < 0;
    for (size_t i = 0; i < 3; i++)
        out[i] = p[reverse ? 2 - i : i];
}

// Where the line from `s` to `e` crosses the line through `a` and `b`; `e` when they are parallel.
static Point crossing(Point a, Point b, Point s, Point e) {
    double ex = b.x - a.x, ey = b.y - a.y, n1 = a.x * b.y - a.y * b.x;
    double dx = s.x - e.x, dy = s.y - e.y, n2 = s.x * e.y - s.y * e.x;
    double d = ey * dx - ex * dy;
    if (!isfinite(d) || fabs(d) < 1e-15) return e;
    Point p = {(n1 * dx + n2 * ex) / d, (n1 * dy + n2 * ey) / d};
    return isfinite(p.x) && isfinite(p.y) ? p : e;
}
static bool is_inside(Point a, Point b, Point p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= -1e-12;
}

// One step of Sutherland-Hodgman clipping: keeps the part of the polygon on the inner side of the
// edge from `a` to `b`. Writes at most two points for each one it reads.
static size_t clip_edge(Point a, Point b, const Point *in, size_t n, Point *out) {
    size_t count = 0;
    Point previous = in[n - 1];
    bool previous_inside = is_inside(a, b, previous);
    for (size_t i = 0; i < n; i++) {
        bool inside = is_inside(a, b, in[i]);
        if (inside != previous_inside) out[count++] = crossing(a, b, previous, in[i]);
        if (inside) out[count++] = in[i];
        previous = in[i];
        previous_inside = inside;
    }
    return count;
}

// How much of the standard gamut the sample covers: area of the overlap divided by the area of the
// standard.
double gamut_coverage(const Point standard[3], const Point sample[3]) {
    if (!all_finite(standard, 3) || !all_finite(sample, 3)) return 0.0;
    double standard_area = fabs(signed_area(standard, 3));
    if (!isfinite(standard_area) || standard_area <= DBL_EPSILON) return 0.0;

    Point clip[3], room[4][3 << 3],
        *shape = room[3]; // each of the three steps can at most double the number of corners
    copy_counter_clockwise(clip, standard);
    copy_counter_clockwise(shape, sample);
    size_t n = 3;
    for (size_t i = 0; i < 3 && n; i++) {
        n = clip_edge(clip[i], clip[(i + 1) % 3], shape, n, room[i]);
        shape = room[i];
    }
    return n >= 3 ? finite_or_zero(fabs(signed_area(shape, n)) / standard_area) : 0.0;
}

// ---- reading the server's answer

// The server is loose about types: numbers may come as text, text as numbers, and anything may be
// null or missing.
enum { MODEL, SERIAL, DATE, METER, GRAY_CCT, DELTA_E, TEXT_COUNT };
static const char *const TEXT_KEYS[TEXT_COUNT] = {
    "model", "ssn_color_calibration", "start_time", "color_meter_model", "srgb_cct", "srgb_delta_e",
};
enum {
    SRGB_GAMMA,
    SDR_GAMMA,
    RED_X,
    RED_Y,
    RED_Z,
    GREEN_X,
    GREEN_Y,
    GREEN_Z,
    BLUE_X,
    BLUE_Y,
    BLUE_Z,
    NUMBER_COUNT
};
static const char *const NUMBER_KEYS[NUMBER_COUNT] = {
    "srgb_calibrated_gamma", "sdr_gamma",       "srgb_color_11_x", "srgb_color_11_y",
    "srgb_color_11_z",       "srgb_color_15_x", "srgb_color_15_y", "srgb_color_15_z",
    "srgb_color_19_x",       "srgb_color_19_y", "srgb_color_19_z",
};
typedef struct {
    const char *text[TEXT_COUNT];
    double number[NUMBER_COUNT];
} ServerRecord;

// A decimal number with white space around it, up to `end` or the end of the text. False for "nan",
// "inf", hexadecimal and anything too large.
static bool parse_decimal(const char *s, char end, double *out) {
    while (is_space((u8)*s))
        s++;
    char *rest;
    *out = read_double(s, &rest);
    for (const char *c = s; c < rest; c++)
        if (*c > '9' && *c != 'e' && *c != 'E') return false;
    if (rest == s || !isfinite(*out)) return false;
    while (is_space((u8)*rest))
        rest++;
    return !*rest || *rest == end;
}

static char *number_text(Arena *a,
                         double d) { // the fewest decimals that still mean the same number
    for (int decimals = 0;; decimals++) {
        char *text = str_fmt(a, "%.*f", decimals, d);
        double back;
        if (parse_double(text, &back) && back == d) return text;
    }
}

static bool read_text_value(Arena *a, const Json *j, const char **out) {
    *out = "";
    if (!j || j->kind == JSON_NULL) return true;
    if (j->kind == JSON_ARRAY || j->kind == JSON_OBJECT) return false;
    *out = j->kind == JSON_STRING   ? j->s
           : j->kind == JSON_DOUBLE ? number_text(a, j->d)
                                    : json_text(a, j, false);
    return true;
}
static bool read_number_value(const Json *j, double *out) {
    *out = json_double(j, 0.0);
    if (json_is(j, JSON_STRING) && !parse_decimal(j->s, 0, out)) *out = 0.0;
    return !j || j->kind == JSON_NULL || j->kind == JSON_INT || j->kind == JSON_DOUBLE
           || j->kind == JSON_STRING;
}

static bool read_record(Arena *a, const Json *j, ServerRecord *out) {
    bool ok = json_is(j, JSON_OBJECT);
    for (size_t i = 0; i < TEXT_COUNT; i++)
        ok &= read_text_value(a, json_get(j, TEXT_KEYS[i]), &out->text[i]);
    for (size_t i = 0; i < NUMBER_COUNT; i++)
        ok &= read_number_value(json_get(j, NUMBER_KEYS[i]), &out->number[i]);
    return ok;
}

// The answer is one record, or a list of them of which the first counts.
static bool read_answer(Arena *a, const char *json, ServerRecord *out, Err *err) {
    while (is_space((u8)*json))
        json++;
    if (*json != '[' && *json != '{') return fail(err, "unexpected color report format");
    const Json *j = json_parse(a, json, err);
    if (!j) return fail_context(err, "invalid color report JSON");
    if (j->kind == JSON_ARRAY && !j->count) return fail(err, "empty calibration report response");
    bool ok = true;
    if (j->kind == JSON_ARRAY) {
        ServerRecord ignored;
        JSON_EACH (item, j)
            ok &= read_record(a, item, item == j->child ? out : &ignored);
    } else {
        ok = read_record(a, j, out);
    }
    return ok || fail(err, "invalid color report JSON: unexpected type of value");
}

// "0.4,0.8,x,1.2": the values that are numbers and not negative.
static double *read_list(Arena *a, const char *text, size_t *count) {
    double *values = NEW_ARRAY(a, double, strlen(text) / 2 + 1),
           v; // each needs a digit and a comma at least
    *count = 0;
    for (const char *part = text; part; part = strchr(part, ',')) {
        if (*part == ',') part++;
        if (parse_decimal(part, ',', &v) && v >= 0) values[(*count)++] = v;
    }
    return values;
}

bool color_report_parse(Arena *a, const char *json, ColorReport *out, Err *err) {
    ServerRecord record;
    *out = (ColorReport){0};
    if (!read_answer(a, json, &record, err)) return false;
    const double *n = record.number;
    ColorReport r = {
        .model = record.text[MODEL],
        .serial = record.text[SERIAL],
        .date = record.text[DATE],
        .color_meter = record.text[METER],
        .srgb_gamma = n[SRGB_GAMMA],
        .sdr_gamma = n[SDR_GAMMA],
        .primaries = {xyz_to_xy(n[RED_X], n[RED_Y], n[RED_Z]),
                      xyz_to_xy(n[GREEN_X], n[GREEN_Y], n[GREEN_Z]),
                      xyz_to_xy(n[BLUE_X], n[BLUE_Y], n[BLUE_Z])},
    };
    double coverage = gamut_coverage(SRGB_PRIMARIES, r.primaries);
    r.srgb_coverage = CLAMP(coverage * 100.0, 0.0, 100.0);
    r.gamut_pass = coverage > 0.99;

    r.delta_e = read_list(a, record.text[DELTA_E], &r.delta_e_count);
    double sum = 0;
    for (size_t i = 0; i < r.delta_e_count; i++) {
        sum += r.delta_e[i];
        r.delta_e_max = MAX(r.delta_e_max, r.delta_e[i]);
    }
    if (r.delta_e_count) r.delta_e_avg = finite_or_zero(sum / (double)r.delta_e_count);

    double *cct = read_list(a, record.text[GRAY_CCT], &r.gray_cct_count);
    r.gray_cct = NEW_ARRAY(a, u32, r.gray_cct_count);
    for (size_t i = 0; i < r.gray_cct_count; i++)
        r.gray_cct[i] = (u32)MIN(round(cct[i]), (double)UINT32_MAX);
    if (r.gray_cct_count)
        r.srgb_cct = r.gray_cct[r.gray_cct_count - 1]; // the last grey step is white
    r.cct_pass = r.srgb_cct >= 6000 && r.srgb_cct <= 7000;
    r.gamma_pass = r.sdr_gamma >= 2.0 && r.sdr_gamma <= 2.4;
    *out = r;
    return true;
}

// ---- fetching

static const char *report_key(Arena *a) {
    const char *key = env_get(a, "ASUS_PROART_REPORT_KEY");
    if (!key) key = read_text(a, config_path(a, "proart_report_key.txt"));
    return is_blank(key) ? NULL : str_trim(a, key);
}

static const char REPORT_URL[] = "https://proart-record.azurewebsites.net/api/factory_color_report";

bool color_report_fetch(Arena *a, const char *serial, ColorReport *out, Err *err) {
    if (is_blank(serial)) return fail(err, "monitor serial number is unavailable");
    const char *key = report_key(a);
    if (!key) {
        return fail(
            err,
            "ASUS factory color report API key not configured; set ASUS_PROART_REPORT_KEY or save the key to "
            "proart_report_key.txt in the config folder");
    }
    Json *serials = json_array(a), *body = json_object(a);
    json_add(serials, json_new_str(a, str_trim(a, serial)));
    json_set(body, "ssn", serials);
    HttpHeader header = {"x-functions-key", key};
    const char *answer = http_post_json(a, REPORT_URL, json_text(a, body, false), &header, 1, 15,
                                        err);
    return answer && color_report_parse(a, answer, out, err);
}

// ---- output

static Json *point_json(Arena *a, Point p) {
    Json *j = json_array(a);
    json_add(j, json_new_double(a, p.x));
    json_add(j, json_new_double(a, p.y));
    return j;
}

Json *color_report_json(Arena *a, const ColorReport *r) {
    Json *primaries = json_array(a), *delta_e = json_array(a), *gray_cct = json_array(a),
         *j = json_object(a);
    for (size_t i = 0; i < 3; i++)
        json_add(primaries, point_json(a, r->primaries[i]));
    for (size_t i = 0; i < r->delta_e_count; i++)
        json_add(delta_e, json_new_double(a, r->delta_e[i]));
    for (size_t i = 0; i < r->gray_cct_count; i++)
        json_add(gray_cct, json_new_int(a, r->gray_cct[i]));
    json_set(j, "model", json_new_str(a, r->model));
    json_set(j, "serial", json_new_str(a, r->serial));
    json_set(j, "date", json_new_str(a, r->date));
    json_set(j, "color_meter", json_new_str(a, r->color_meter));
    json_set(j, "srgb_gamma", json_new_double(a, r->srgb_gamma));
    json_set(j, "sdr_gamma", json_new_double(a, r->sdr_gamma));
    json_set(j, "srgb_cct", json_new_int(a, r->srgb_cct));
    json_set(j, "srgb_coverage_pct", json_new_double(a, r->srgb_coverage));
    json_set(j, "srgb_primaries", primaries);
    json_set(j, "delta_e_values", delta_e);
    json_set(j, "delta_e_avg", json_new_double(a, r->delta_e_avg));
    json_set(j, "delta_e_max", json_new_double(a, r->delta_e_max));
    json_set(j, "gray_cct", gray_cct);
    json_set(j, "gamut_pass", json_new_bool(a, r->gamut_pass));
    json_set(j, "cct_pass", json_new_bool(a, r->cct_pass));
    json_set(j, "gamma_pass", json_new_bool(a, r->gamma_pass));
    return j;
}

static void put_escaped(Buf *b, const char *s) {
    for (; *s; s++) {
        switch (*s) {
        case '&': buf_puts(b, "&amp;"); break;
        case '<': buf_puts(b, "&lt;"); break;
        case '>': buf_puts(b, "&gt;"); break;
        case '"': buf_puts(b, "&quot;"); break;
        case '\'': buf_puts(b, "&#x27;"); break;
        default: buf_putc(b, *s);
        }
    }
}
static const char *verdict(bool ok) {
    return ok ? "PASS" : "CHECK";
}

// Corner points in the 300 x 300 diagram, which shows x from 0 to 0.8 and y from 0 to 0.9.
static void put_triangle(Buf *b, const Point p[3]) {
    for (size_t i = 0; i < 3; i++) {
        double x = finite_or_zero(p[i].x), y = finite_or_zero(p[i].y);
        buf_fmt(b, "%s%.1f,%.1f", i ? " " : "", 30.0 + CLAMP(x, 0.0, 0.8) / 0.8 * 240.0,
                270.0 - CLAMP(y, 0.0, 0.9) / 0.9 * 240.0);
    }
}

// One bar per colour patch, 140 high for a Delta-E of 5 or more. Always fits in the 520 between the
// margins.
static void put_delta_e_bars(Buf *b, const ColorReport *r) {
    if (!r->delta_e_count) return;
    double slot = 520.0 / (double)r->delta_e_count;
    double gap = r->delta_e_count > 1 ? MIN(slot * 0.2, 2.0) : 0.0;
    double width = MIN(slot - gap, 18.0);
    for (size_t i = 0; i < r->delta_e_count; i++) {
        double value = finite_or_zero(r->delta_e[i]);
        value = CLAMP(value, 0.0, 5.0);
        double height = value / 5.0 * 140.0;
        buf_fmt(b,
                "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\" rx=\"2\"/>",
                20.0 + (double)i * (width + gap), 160.0 - height, width, height,
                value <= 2.0 ? "#9ccfd8" : "#eb6f92");
    }
}

static const char STYLE[] =
    "<style>body{font-family:system-ui,sans-serif;max-width:900px;margin:2rem auto;padding:0 1.5rem;color:#1f2328;background:#fff}"
    ".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:12px;margin:16px 0}"
    ".card{border:1px solid #d0d7de;border-radius:8px;padding:12px}.label{font-size:12px;color:#57606a}"
    ".val{font-size:20px;font-weight:600;margin-top:4px}"
    "svg{border:1px solid #d0d7de;border-radius:8px;background:#0f1117;margin-top:8px}@media print{body{margin:0}}</style>";

static void put_field(Buf *b, const char *label, const char *value) {
    buf_fmt(b, "<strong>%s:</strong> ", label);
    put_escaped(b, value);
}
static void put_card(Buf *b, const char *label, const char *value) {
    buf_fmt(b, "<div class=\"card\"><div class=\"label\">%s</div><div class=\"val\">%s</div></div>",
            label, value);
}

static void put_cards(Buf *b, const ColorReport *r) {
    Arena *a = b->arena;
    buf_puts(b, "<div class=\"grid\">");
    put_card(b, str_fmt(a, "sRGB Coverage (%s)", verdict(r->gamut_pass)),
             str_fmt(a, "%.2f%%", finite_or_zero(r->srgb_coverage)));
    put_card(
        b, "Delta-E Avg / Max",
        str_fmt(a, "%.2f / %.2f", finite_or_zero(r->delta_e_avg), finite_or_zero(r->delta_e_max)));
    put_card(b, str_fmt(a, "Color Temp (%s)", verdict(r->cct_pass)),
             str_fmt(a, "%u K", r->srgb_cct));
    put_card(
        b, str_fmt(a, "sRGB / SDR Gamma (%s)", verdict(r->gamma_pass)),
        str_fmt(a, "%.2f / %.2f", finite_or_zero(r->srgb_gamma), finite_or_zero(r->sdr_gamma)));
    buf_puts(b, "</div>\n");
}

char *color_report_html(Arena *a, const ColorReport *r) {
    static const char SEPARATOR[] = " &nbsp;|&nbsp; ";
    Buf b = {.arena = a};
    buf_puts(
        &b,
        "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><title>ASUS Color Calibration Report \u2014 ");
    put_escaped(&b, r->model);
    buf_fmt(&b, "</title>\n%s</head><body>\n<h1>Factory Color Calibration Report</h1><p>", STYLE);
    put_field(&b, "Model", r->model);
    buf_puts(&b, SEPARATOR);
    put_field(&b, "Serial", r->serial);
    buf_puts(&b, SEPARATOR);
    put_field(&b, "Date", r->date);
    buf_puts(&b, SEPARATOR);
    put_field(&b, "Meter", r->color_meter);
    buf_puts(&b, "</p>\n");
    put_cards(&b, r);

    buf_puts(
        &b,
        "<h2>CIE 1931 Gamut Comparison</h2><svg width=\"300\" height=\"300\" viewBox=\"0 0 300 300\"><polygon points=\"");
    put_triangle(&b, SRGB_PRIMARIES);
    buf_puts(
        &b,
        "\" fill=\"none\" stroke=\"#9ccfd8\" stroke-width=\"2\" stroke-dasharray=\"4 3\"/><polygon points=\"");
    put_triangle(&b, r->primaries);
    buf_puts(&b,
             "\" fill=\"rgba(196,167,231,0.3)\" stroke=\"#c4a7e7\" stroke-width=\"2\"/></svg>\n");

    buf_puts(
        &b,
        "<h2>Delta-E Color Accuracy</h2><svg width=\"560\" height=\"180\" viewBox=\"0 0 560 180\">"
        "<line x1=\"20\" y1=\"104\" x2=\"540\" y2=\"104\" stroke=\"#f6c177\" stroke-dasharray=\"4 3\"/>");
    put_delta_e_bars(&b, r);
    buf_puts(&b, "</svg></body></html>");
    return buf_str(&b);
}

bool color_report_save(const ColorReport *r, const char *path, Err *err) {
    Arena t = {0};
    const char *folder = path_folder(&t, path);
    if (*folder)
        make_dirs(folder,
                  NULL); // when this fails, so does writing the file, and that error names the path
    bool ok = write_text(path, color_report_html(&t, r), err) || fail_context(err, "%s", path);
    arena_release(&t);
    return ok;
}
