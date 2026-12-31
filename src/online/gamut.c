#include "gamut.h"
#include <float.h>
#include <math.h>
#include <string.h>

const Point SRGB_PRIMARIES[3] = {{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}};

double finite_or_zero(double value) {
    return isfinite(value) ? value : 0.0;
}

Point xyz_to_xy(double x, double y, double z) {
    double sum = x + y + z;
    if (!isfinite(sum) || sum <= DBL_EPSILON) return (Point){0, 0};
    return (Point){x / sum, y / sum};
}

static bool all_finite(const Point *p, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (!isfinite(p[i].x) || !isfinite(p[i].y)) return false;
    return true;
}

// Positive when the corners run counter-clockwise.
static double signed_area(const Point *p, size_t n) {
    double sum = 0;
    for (size_t i = 0; i < n; i++) {
        Point a = p[i];
        Point b = i + 1 < n ? p[i + 1] : p[0];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum * 0.5;
}
double polygon_area(const Point *p, size_t n) {
    if (n < 3 || !all_finite(p, n)) return 0.0;
    return finite_or_zero(fabs(signed_area(p, n)));
}

static void copy_counter_clockwise(Point out[3], const Point p[3]) {
    bool reverse = signed_area(p, 3) < 0;
    for (size_t i = 0; i < 3; i++)
        out[i] = p[reverse ? 2 - i : i];
}

// Where the line from `s` to `e` crosses the line through `a` and `b`; `e` when they are parallel.
static Point crossing(Point a, Point b, Point s, Point e) {
    double edge_x = b.x - a.x, edge_y = b.y - a.y;
    double line_x = s.x - e.x, line_y = s.y - e.y;
    double determinant = edge_y * line_x - edge_x * line_y;
    if (!isfinite(determinant) || fabs(determinant) < 1e-15) return e;
    double edge_cross = a.x * b.y - a.y * b.x;
    double line_cross = s.x * e.y - s.y * e.x;
    Point p = {(edge_cross * line_x + line_cross * edge_x) / determinant,
               (edge_cross * line_y + line_cross * edge_y) / determinant};
    return isfinite(p.x) && isfinite(p.y) ? p : e;
}

// Whether `p` is on the inner side of the edge from `a` to `b` of a counter-clockwise shape.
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

double gamut_coverage(const Point standard[3], const Point sample[3]) {
    if (!all_finite(standard, 3) || !all_finite(sample, 3)) return 0.0;
    double standard_area = fabs(signed_area(standard, 3));
    if (!isfinite(standard_area) || standard_area <= DBL_EPSILON) return 0.0;

    // Each of the three steps can at most double the number of corners.
    enum { MAX_CORNERS = 3 * 2 * 2 * 2 };
    Point clip[3], shape[MAX_CORNERS], clipped[MAX_CORNERS];
    copy_counter_clockwise(clip, standard);
    copy_counter_clockwise(shape, sample);
    size_t corners = 3;
    for (size_t i = 0; i < 3 && corners; i++) {
        corners = clip_edge(clip[i], clip[(i + 1) % 3], shape, corners, clipped);
        memcpy(shape, clipped, corners * sizeof *shape);
    }
    if (corners < 3) return 0.0;
    return finite_or_zero(fabs(signed_area(shape, corners)) / standard_area);
}
