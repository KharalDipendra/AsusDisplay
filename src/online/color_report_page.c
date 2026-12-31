// The factory report as a web page of its own.
#include "color_report.h"
#include "base/buf.h"
#include "base/file.h"
#include "base/text.h"

// Everything from the server goes through here, so that it cannot add anything to the page.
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

// ---- heading

// clang-format off
static const char STYLE[] =
    "<style>body{font-family:system-ui,sans-serif;max-width:900px;margin:2rem auto;padding:0 1.5rem;color:#1f2328;background:#fff}"
    ".grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:12px;margin:16px 0}"
    ".card{border:1px solid #d0d7de;border-radius:8px;padding:12px}.label{font-size:12px;color:#57606a}"
    ".val{font-size:20px;font-weight:600;margin-top:4px}"
    "svg{border:1px solid #d0d7de;border-radius:8px;background:#0f1117;margin-top:8px}@media print{body{margin:0}}</style>";
// clang-format on

static void put_field(Buf *b, const char *label, const char *value) {
    buf_fmt(b, "<strong>%s:</strong> ", label);
    put_escaped(b, value);
}

static void put_heading(Buf *b, const ColorReport *r) {
    static const char SEPARATOR[] = " &nbsp;|&nbsp; ";
    buf_puts(b, "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
                "<title>ASUS Color Calibration Report \u2014 ");
    put_escaped(b, r->model);
    buf_fmt(b, "</title>\n%s</head><body>\n<h1>Factory Color Calibration Report</h1><p>", STYLE);
    put_field(b, "Model", r->model);
    buf_puts(b, SEPARATOR);
    put_field(b, "Serial", r->serial);
    buf_puts(b, SEPARATOR);
    put_field(b, "Date", r->date);
    buf_puts(b, SEPARATOR);
    put_field(b, "Meter", r->color_meter);
    buf_puts(b, "</p>\n");
}

// ---- results

static const char *verdict(bool ok) {
    return ok ? "PASS" : "CHECK";
}

static void put_card(Buf *b, const char *label, const char *value) {
    buf_fmt(b, "<div class=\"card\"><div class=\"label\">%s</div><div class=\"val\">%s</div></div>",
            label, value);
}

static void put_cards(Buf *b, const ColorReport *r) {
    Arena *a = b->arena;
    char *coverage = str_fmt(a, "%.2f%%", finite_or_zero(r->srgb_coverage));
    char *delta_e = str_fmt(a, "%.2f / %.2f", finite_or_zero(r->delta_e_avg),
                            finite_or_zero(r->delta_e_max));
    char *cct = str_fmt(a, "%u K", r->srgb_cct);
    char *gamma = str_fmt(a, "%.2f / %.2f", finite_or_zero(r->srgb_gamma),
                          finite_or_zero(r->sdr_gamma));
    buf_puts(b, "<div class=\"grid\">");
    put_card(b, str_fmt(a, "sRGB Coverage (%s)", verdict(r->gamut_pass)), coverage);
    put_card(b, "Delta-E Avg / Max", delta_e);
    put_card(b, str_fmt(a, "Color Temp (%s)", verdict(r->cct_pass)), cct);
    put_card(b, str_fmt(a, "sRGB / SDR Gamma (%s)", verdict(r->gamma_pass)), gamma);
    buf_puts(b, "</div>\n");
}

// ---- gamut diagram

// 300 x 300 with a margin of 30. Shows x from 0 to 0.8 and y from 0 to 0.9.
static void put_triangle(Buf *b, const Point corners[3]) {
    for (size_t i = 0; i < 3; i++) {
        double x = finite_or_zero(corners[i].x), y = finite_or_zero(corners[i].y);
        double across = 30.0 + CLAMP(x, 0.0, 0.8) / 0.8 * 240.0;
        double down = 270.0 - CLAMP(y, 0.0, 0.9) / 0.9 * 240.0;
        buf_fmt(b, "%s%.1f,%.1f", i ? " " : "", across, down);
    }
}

static void put_gamut(Buf *b, const ColorReport *r) {
    buf_puts(b, "<h2>CIE 1931 Gamut Comparison</h2>"
                "<svg width=\"300\" height=\"300\" viewBox=\"0 0 300 300\"><polygon points=\"");
    put_triangle(b, SRGB_PRIMARIES);
    buf_puts(b, "\" fill=\"none\" stroke=\"#9ccfd8\" stroke-width=\"2\" stroke-dasharray=\"4 3\"/>"
                "<polygon points=\"");
    put_triangle(b, r->primaries);
    buf_puts(b,
             "\" fill=\"rgba(196,167,231,0.3)\" stroke=\"#c4a7e7\" stroke-width=\"2\"/></svg>\n");
}

// ---- Delta-E chart

// One bar for each colour patch, 140 high for a Delta-E of 5 or more. Always fits in the 520
// between the margins.
static void put_bars(Buf *b, const double *delta_e, size_t count) {
    if (!count) return;
    double slot = 520.0 / (double)count;
    double gap = count > 1 ? MIN(slot * 0.2, 2.0) : 0.0;
    double width = MIN(slot - gap, 18.0);
    for (size_t i = 0; i < count; i++) {
        double value = finite_or_zero(delta_e[i]);
        value = CLAMP(value, 0.0, 5.0);
        double x = 20.0 + (double)i * (width + gap);
        double height = value / 5.0 * 140.0;
        const char *color = value <= 2.0 ? "#9ccfd8" : "#eb6f92";
        buf_fmt(b,
                "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"%s\" rx=\"2\"/>",
                x, 160.0 - height, width, height, color);
    }
}

// The line is at 2, up to which a difference counts as good.
static void put_delta_e(Buf *b, const ColorReport *r) {
    buf_puts(
        b,
        "<h2>Delta-E Color Accuracy</h2><svg width=\"560\" height=\"180\" viewBox=\"0 0 560 180\">"
        "<line x1=\"20\" y1=\"104\" x2=\"540\" y2=\"104\" stroke=\"#f6c177\" "
        "stroke-dasharray=\"4 3\"/>");
    put_bars(b, r->delta_e, r->delta_e_count);
    buf_puts(b, "</svg>");
}

// ---- page

char *color_report_html(Arena *a, const ColorReport *r) {
    Buf b = {.arena = a};
    put_heading(&b, r);
    put_cards(&b, r);
    put_gamut(&b, r);
    put_delta_e(&b, r);
    buf_puts(&b, "</body></html>");
    return buf_str(&b);
}

bool color_report_save(const ColorReport *r, const char *path, Err *err) {
    Arena t = {0};
    const char *folder = path_folder(&t, path);
    // When this fails, so does writing the file, and that error names the path.
    if (*folder) make_dirs(folder, NULL);
    bool ok = write_text(path, color_report_html(&t, r), err) || fail_context(err, "%s", path);
    arena_release(&t);
    return ok;
}
