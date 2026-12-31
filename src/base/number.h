// Numbers and switches from text that people or other programs wrote.
#pragma once
#include "types.h"

// These three take a whole string and say false if anything in it does not belong there.

// Decimal, maybe with a minus, or hexadecimal with 0x. No plus sign. White space around it is fine.
bool parse_number(const char *s, i64 *out);
// Whatever read_double() takes.
bool parse_double(const char *s, double *out);
// on, 1, true, yes; off, 0, false, no.
bool parse_bool(const char *s, bool *out);

// strtod(), but faster for numbers like 0.4124, which files of measurements are full of.
double read_double(const char *s, char **end);
