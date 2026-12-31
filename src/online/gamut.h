// The range of colours a display can show, as a triangle in the CIE 1931 diagram, and how much of a
// standard one it covers. Numbers that are not finite never come out.
#pragma once
#include "base/types.h"

typedef struct {
    double x, y;
} Point;

// Red, green and blue.
extern const Point SRGB_PRIMARIES[3];

double finite_or_zero(double value);
// The place in the diagram of a measured colour. 0, 0 for black.
Point xyz_to_xy(double x, double y, double z);
double polygon_area(const Point *p, size_t n);
// The area of the overlap divided by the area of the standard: 1 when all of it is covered.
double gamut_coverage(const Point standard[3], const Point sample[3]);
