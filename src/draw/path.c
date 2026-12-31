#include "path.h"
#include "base/text.h"
#include <math.h>

#define FLATNESS 0.03f // pixels a straight piece may stray from the curve

void raster_start(Raster *r, Arena *a, int width, int height) {
    *r = (Raster){.width = width, .height = height};
    r->area = NEW_ARRAY(a, float, (size_t)(width + 2) * (size_t)height);
}

// Each cell collects how much the coverage changes from the pixel on its left. An edge that crosses
// a pixel splits its height between that pixel and the next, so that a running sum over the row
// gives the exact covered area of every pixel.
static void add_row_edge(float *row, float x0, float x1, float height) {
    float left = MIN(x0, x1), right = MAX(x0, x1);
    int first = (int)left, last = (int)right;
    if (first == last) {
        float spill = (0.5f * (left + right) - (float)first) * height;
        row[first] += height - spill;
        row[first + 1] += spill;
        return;
    }
    float slope = height / (right - left); // height per pixel travelled
    float before = 0;                      // coverage given out so far
    for (int x = first; x <= last; x++) {
        float from = MAX(left, (float)x), to = MIN(right, (float)(x + 1));
        float rise = slope * (to - from);
        float inside = rise * ((float)(x + 1) - 0.5f * (from + to));
        row[x] += inside;
        row[x + 1] += rise - inside;
        before += rise;
    }
    row[last + 1] += height - before; // rounding: the row has to add up to exactly `height`
}

// An edge that is inside the mask from left to right. Rows outside the mask are skipped.
static void add_edge(Raster *r, float x0, float y0, float x1, float y1) {
    float sign = 1;
    if (y0 > y1) {
        float t = x0;
        x0 = x1;
        x1 = t;
        t = y0;
        y0 = y1;
        y1 = t;
        sign = -1;
    }
    float slope = (x1 - x0) / (y1 - y0), bottom = MIN(y1, (float)r->height);
    float y = MAX(y0, 0), x = x0 + (y - y0) * slope;
    for (int row = (int)y; y < bottom; row++) {
        float next_y = MIN((float)(row + 1), bottom);
        float next_x = next_y == y1 ? x1 : x0 + (next_y - y0) * slope;
        next_x = CLAMP(next_x, 0, (float)r->width);
        x = CLAMP(x, 0, (float)r->width);
        add_row_edge(r->area + (size_t)row * (size_t)(r->width + 2), x, next_x,
                     sign * (next_y - y));
        x = next_x;
        y = next_y;
    }
}

// Cuts the edge where it crosses x = limit and moves the part outside onto the limit. What lies
// left of the mask still covers everything to its right, and what lies right of it covers nothing.
static void add_clipped_edge(Raster *r, float x0, float y0, float x1, float y1) {
    const float limits[2] = {0, (float)r->width};
    float cuts[4] = {0, 1, 1, 1};
    int count = 1;
    for (int i = 0; i < 2; i++) {
        if ((x0 < limits[i]) != (x1 < limits[i]))
            cuts[count++] = CLAMP((limits[i] - x0) / (x1 - x0), 0, 1);
    }
    if (count == 3 && cuts[1] > cuts[2]) {
        float t = cuts[1];
        cuts[1] = cuts[2];
        cuts[2] = t;
    }
    cuts[count] = 1;
    for (int i = 0; i < count; i++) {
        float xa = x0 + cuts[i] * (x1 - x0), xb = x0 + cuts[i + 1] * (x1 - x0);
        float ya = y0 + cuts[i] * (y1 - y0), yb = y0 + cuts[i + 1] * (y1 - y0);
        if (ya == yb) continue;
        add_edge(r, CLAMP(xa, 0, limits[1]), ya, CLAMP(xb, 0, limits[1]), yb);
    }
}

void raster_line(Raster *r, float x, float y) {
    if (y != r->y) add_clipped_edge(r, r->x, r->y, x, y);
    r->x = x;
    r->y = y;
}
static void raster_close(Raster *r) {
    raster_line(r, r->start_x, r->start_y);
}
void raster_move(Raster *r, float x, float y) {
    raster_close(r);
    r->x = r->start_x = x;
    r->y = r->start_y = y;
}

static int pieces(float bend) {
    return CLAMP((int)ceilf(sqrtf(bend / FLATNESS)), 1, 64);
}

void raster_quad(Raster *r, float cx, float cy, float x, float y) {
    float x0 = r->x, y0 = r->y;
    int n = pieces(0.25f * hypotf(x0 - 2 * cx + x, y0 - 2 * cy + y));
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n, u = 1 - t;
        raster_line(r, u * u * x0 + 2 * u * t * cx + t * t * x,
                    u * u * y0 + 2 * u * t * cy + t * t * y);
    }
    raster_line(r, x, y);
}

void raster_cubic(Raster *r, float c1x, float c1y, float c2x, float c2y, float x, float y) {
    float x0 = r->x, y0 = r->y;
    float bend1 = hypotf(x0 - 2 * c1x + c2x, y0 - 2 * c1y + c2y),
          bend2 = hypotf(c1x - 2 * c2x + x, c1y - 2 * c2y + y);
    int n = pieces(0.75f * MAX(bend1, bend2));
    for (int i = 1; i < n; i++) {
        float t = (float)i / (float)n, u = 1 - t;
        float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
        raster_line(r, a * x0 + b * c1x + c * c2x + d * x, a * y0 + b * c1y + c * c2y + d * y);
    }
    raster_line(r, x, y);
}

void raster_finish(Raster *r, FillRule rule, u8 *mask) {
    raster_close(r);
    for (int y = 0; y < r->height; y++) {
        const float *row = r->area + (size_t)y * (size_t)(r->width + 2);
        float winding = 0;
        for (int x = 0; x < r->width; x++) {
            winding += row[x];
            float cover = fabsf(winding);
            if (rule == FILL_EVENODD) {
                cover = fmodf(cover, 2);
                if (cover > 1) cover = 2 - cover;
            }
            *mask++ = (u8)(MIN(cover, 1) * 255 + 0.5f);
        }
    }
}

// ---- SVG path data

typedef struct {
    const char *p;
    bool bad;
} Scanner;

static void skip_separators(Scanner *s) {
    while (is_space((u8)*s->p) || *s->p == ',')
        s->p++;
}

static float scan_number(Scanner *s) {
    skip_separators(s);
    float sign = 1, value = 0, place = 1;
    bool digits = false;
    if (*s->p == '-') {
        sign = -1;
        s->p++;
    }
    for (; is_digit((u8)*s->p); s->p++) {
        value = value * 10 + (float)(*s->p - '0');
        digits = true;
    }
    if (*s->p == '.') s->p++;
    for (; is_digit((u8)*s->p); s->p++) {
        value += (float)(*s->p - '0') * (place *= 0.1f);
        digits = true;
    }
    if (!digits) s->bad = true;
    return sign * value;
}
static bool scan_flag(Scanner *s) { // may be glued to what follows: "0 11.5"
    skip_separators(s);
    if (*s->p != '0' && *s->p != '1') {
        s->bad = true;
        return false;
    }
    return *s->p++ == '1';
}

typedef struct {
    Raster *raster;
    float scale, dx, dy, x, y, start_x, start_y;
} SvgPen; // x, y in the units of the path

static void svg_move(SvgPen *pen, float x, float y) {
    raster_move(pen->raster, x * pen->scale + pen->dx, y * pen->scale + pen->dy);
    pen->x = pen->start_x = x;
    pen->y = pen->start_y = y;
}
static void svg_line(SvgPen *pen, float x, float y) {
    raster_line(pen->raster, x * pen->scale + pen->dx, y * pen->scale + pen->dy);
    pen->x = x;
    pen->y = y;
}
// A piece of a circle between the pen and (x, y). No icon has an ellipse.
static void svg_arc(SvgPen *pen, float radius, bool large, bool clockwise, float x, float y) {
    float half_x = 0.5f * (x - pen->x), half_y = 0.5f * (y - pen->y), half = hypotf(half_x, half_y);
    if (half == 0) return;
    radius = MAX(radius, half);
    float away = sqrtf(radius * radius - half * half)
                 / half; // from the middle of the chord to the centre, in half chords
    if (large == clockwise) away = -away;
    float cx = pen->x + half_x - half_y * away, cy = pen->y + half_y + half_x * away;
    const float turn = 2 * (float)M_PI;
    float from = atan2f(pen->y - cy, pen->x - cx), sweep = atan2f(y - cy, x - cx) - from;
    if (clockwise && sweep < 0) sweep += turn;
    if (!clockwise && sweep > 0) sweep -= turn;
    int n = MAX(pieces(radius * pen->scale * sweep * sweep / 8), 1);
    for (int i = 1; i < n; i++) {
        float angle = from + sweep * (float)i / (float)n;
        svg_line(pen, cx + radius * cosf(angle), cy + radius * sinf(angle));
    }
    svg_line(pen, x, y);
}
static void svg_cubic(SvgPen *pen, const float at[6]) {
    float s = pen->scale, dx = pen->dx, dy = pen->dy;
    raster_cubic(pen->raster, at[0] * s + dx, at[1] * s + dy, at[2] * s + dx, at[3] * s + dy,
                 at[4] * s + dx, at[5] * s + dy);
    pen->x = at[4];
    pen->y = at[5];
}

static bool svg_command(SvgPen *pen, Scanner *s, char command) {
    bool relative = command >= 'a';
    float ox = relative ? pen->x : 0, oy = relative ? pen->y : 0, at[6];
    int numbers = 0;
    switch (to_upper(command)) {
    case 'M':
    case 'L': numbers = 2; break;
    case 'H':
    case 'V': numbers = 1; break;
    case 'C': numbers = 6; break;
    case 'A': {
        float radius = scan_number(s);
        scan_number(s); // the other radius, always the same
        scan_number(s); // rotation, which means nothing for a circle
        bool large = scan_flag(s), clockwise = scan_flag(s);
        at[0] = scan_number(s), at[1] = scan_number(s);
        if (!s->bad) svg_arc(pen, radius, large, clockwise, ox + at[0], oy + at[1]);
        return !s->bad;
    }
    case 'Z': svg_line(pen, pen->start_x, pen->start_y); return true;
    default: return false;
    }
    for (int i = 0; i < numbers; i++)
        at[i] = scan_number(s) + (i % 2 ? oy : ox);
    if (s->bad) return false;
    switch (to_upper(command)) {
    case 'M': svg_move(pen, at[0], at[1]); break;
    case 'L': svg_line(pen, at[0], at[1]); break;
    case 'H': svg_line(pen, at[0], pen->y); break;
    case 'V': svg_line(pen, pen->x, at[0] - ox + oy); break;
    default: svg_cubic(pen, at);
    }
    return true;
}

void raster_svg_path(Raster *r, const char *data, float scale, float dx, float dy) {
    SvgPen pen = {.raster = r, .scale = scale, .dx = dx, .dy = dy};
    Scanner s = {data, false};
    char command = 0;
    for (;;) {
        skip_separators(&s);
        if (!*s.p) return;
        if (to_upper(*s.p) >= 'A' && to_upper(*s.p) <= 'Z')
            command = *s.p++;
        else if (command == 'M')
            command = 'L'; // more points after a move are lines
        else if (command == 'm')
            command = 'l';
        else if (to_upper(command) == 'Z')
            return; // takes no numbers
        if (!svg_command(&pen, &s, command)) return;
    }
}
