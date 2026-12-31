// Reads the path data of SVG files: a letter for what to do, then its numbers. Small letters count
// from where the pen is.
#include "path.h"
#include "base/text.h"
#include <math.h>

// ---- reading

typedef struct {
    const char *at;
    bool failed;
} Scanner;

static void skip_separators(Scanner *s) {
    while (is_space((u8)*s->at) || *s->at == ',')
        s->at++;
}

static float scan_number(Scanner *s) {
    skip_separators(s);
    float sign = 1, value = 0, place = 1;
    bool has_digits = false;
    if (*s->at == '-') {
        sign = -1;
        s->at++;
    }
    for (; is_digit((u8)*s->at); s->at++) {
        value = value * 10 + (float)(*s->at - '0');
        has_digits = true;
    }
    if (*s->at == '.') s->at++;
    for (; is_digit((u8)*s->at); s->at++) {
        place *= 0.1f;
        value += (float)(*s->at - '0') * place;
        has_digits = true;
    }
    if (!has_digits) s->failed = true;
    return sign * value;
}

// Flags are one digit and may be glued to what follows: "0 11.5" are two flags and a half.
static bool scan_flag(Scanner *s) {
    skip_separators(s);
    if (*s->at != '0' && *s->at != '1') {
        s->failed = true;
        return false;
    }
    return *s->at++ == '1';
}

// ---- drawing

typedef struct {
    Raster *raster;
    float scale, dx, dy;    // from the path's units to pixels
    float x, y;             // in the units of the path, like everything below
    float start_x, start_y; // of the contour
} SvgPen;

static float pixel_x(const SvgPen *pen, float x) {
    return x * pen->scale + pen->dx;
}

static float pixel_y(const SvgPen *pen, float y) {
    return y * pen->scale + pen->dy;
}

static void svg_move(SvgPen *pen, float x, float y) {
    raster_move(pen->raster, pixel_x(pen, x), pixel_y(pen, y));
    pen->x = pen->start_x = x;
    pen->y = pen->start_y = y;
}

static void svg_line(SvgPen *pen, float x, float y) {
    raster_line(pen->raster, pixel_x(pen, x), pixel_y(pen, y));
    pen->x = x;
    pen->y = y;
}

static void svg_cubic(SvgPen *pen, const float at[6]) {
    raster_cubic(pen->raster, pixel_x(pen, at[0]), pixel_y(pen, at[1]), pixel_x(pen, at[2]),
                 pixel_y(pen, at[3]), pixel_x(pen, at[4]), pixel_y(pen, at[5]));
    pen->x = at[4];
    pen->y = at[5];
}

typedef struct {
    float radius;
    bool large, clockwise; // which of the four pieces that fit
    float x, y;            // the end
} Arc;

// A piece of a circle, starting at the pen. No icon has an ellipse.
static void svg_arc(SvgPen *pen, Arc arc) {
    float half_x = 0.5f * (arc.x - pen->x), half_y = 0.5f * (arc.y - pen->y);
    float half = hypotf(half_x, half_y); // of the chord
    if (half == 0) return;
    float radius = MAX(arc.radius, half);
    // How far the centre is from the middle of the chord, in half chords.
    float away = sqrtf(radius * radius - half * half) / half;
    if (arc.large == arc.clockwise) away = -away;
    float cx = pen->x + half_x - half_y * away, cy = pen->y + half_y + half_x * away;

    const float full_turn = 2 * (float)M_PI;
    float from = atan2f(pen->y - cy, pen->x - cx);
    float sweep = atan2f(arc.y - cy, arc.x - cx) - from;
    if (arc.clockwise && sweep < 0) sweep += full_turn;
    if (!arc.clockwise && sweep > 0) sweep -= full_turn;

    int pieces = curve_pieces(radius * pen->scale * sweep * sweep / 8);
    for (int i = 1; i < pieces; i++) {
        float angle = from + sweep * (float)i / (float)pieces;
        svg_line(pen, cx + radius * cosf(angle), cy + radius * sinf(angle));
    }
    svg_line(pen, arc.x, arc.y);
}

// ---- commands

static Arc scan_arc(Scanner *s, float origin_x, float origin_y) {
    Arc arc = {.radius = scan_number(s)};
    scan_number(s); // the other radius, always the same
    scan_number(s); // rotation, which means nothing for a circle
    arc.large = scan_flag(s);
    arc.clockwise = scan_flag(s);
    arc.x = origin_x + scan_number(s);
    arc.y = origin_y + scan_number(s);
    return arc;
}

static int number_count(char command) {
    switch (to_upper(command)) {
    case 'M':
    case 'L': return 2;
    case 'H':
    case 'V': return 1;
    case 'C': return 6;
    default: return 0;
    }
}

// Reads the numbers of a command and carries it out. Returns false when it cannot.
static bool run_command(SvgPen *pen, Scanner *s, char command) {
    bool relative = command >= 'a';
    float origin_x = relative ? pen->x : 0, origin_y = relative ? pen->y : 0;
    char kind = (char)to_upper(command);
    if (kind == 'A') {
        Arc arc = scan_arc(s, origin_x, origin_y);
        if (!s->failed) svg_arc(pen, arc);
        return !s->failed;
    }

    float at[6]; // x and y in turns, except that V has only a y
    int count = number_count(command);
    for (int i = 0; i < count; i++)
        at[i] = scan_number(s) + (i % 2 || kind == 'V' ? origin_y : origin_x);
    if (s->failed) return false;
    switch (kind) {
    case 'M': svg_move(pen, at[0], at[1]); return true;
    case 'L': svg_line(pen, at[0], at[1]); return true;
    case 'H': svg_line(pen, at[0], pen->y); return true;
    case 'V': svg_line(pen, pen->x, at[0]); return true;
    case 'C': svg_cubic(pen, at); return true;
    case 'Z': svg_line(pen, pen->start_x, pen->start_y); return true;
    default: return false;
    }
}

// The command for numbers that follow without a letter: the one before again, except that more
// points after a move are lines. 0: none, after Z.
static char repeated(char command) {
    if (command == 'M') return 'L';
    if (command == 'm') return 'l';
    return to_upper(command) == 'Z' ? 0 : command;
}

void raster_svg_path(Raster *r, const char *data, float scale, float dx, float dy) {
    SvgPen pen = {.raster = r, .scale = scale, .dx = dx, .dy = dy};
    Scanner s = {.at = data};
    char command = 0;
    for (;;) {
        skip_separators(&s);
        if (!*s.at) return;
        bool is_letter = to_upper(*s.at) >= 'A' && to_upper(*s.at) <= 'Z';
        command = is_letter ? *s.at++ : repeated(command);
        if (!run_command(&pen, &s, command)) return;
    }
}
