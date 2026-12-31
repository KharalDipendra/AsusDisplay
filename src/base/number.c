#include "number.h"
#include "text.h"
#include <stdlib.h>

// Reads digits up to the first character that is none. False if there are none or `limit` is
// passed.
static bool read_digits(const char **s, u32 base, u64 limit, u64 *out) {
    const char *start = *s;
    u64 value = 0;
    for (;; ++*s) {
        int digit = hex_digit((u8) * *s);
        if (digit < 0 || digit >= (int)base) break;
        if (value > (limit - (u64)digit) / base) return false;
        value = value * base + (u64)digit;
    }
    *out = value;
    return *s > start;
}

bool parse_number(const char *s, i64 *out) {
    while (is_space((u8)*s))
        s++;
    u64 value;
    if (s[0] == '0' && to_lower(s[1]) == 'x') {
        s += 2;
        if (!read_digits(&s, 16, INT64_MAX, &value) || !is_blank(s)) return false;
        *out = (i64)value;
        return true;
    }
    bool negative = *s == '-';
    if (negative) s++;
    // The lowest number is one further from 0 than the highest.
    u64 limit = (u64)INT64_MAX + negative;
    if (!read_digits(&s, 10, limit, &value) || !is_blank(s)) return false;
    *out = (i64)(negative ? 0 - value : value);
    return true;
}

bool parse_bool(const char *s, bool *out) {
    static const struct {
        const char *word;
        bool value;
    } WORDS[] = {
        {"on", true},   {"1", true},  {"true", true},   {"yes", true},
        {"off", false}, {"0", false}, {"false", false}, {"no", false},
    };
    for (size_t i = 0; i < COUNT(WORDS); i++)
        if (str_is(s, WORDS[i].word)) {
            *out = WORDS[i].value;
            return true;
        }
    return false;
}

double read_double(const char *s, char **end) {
    // A double holds 15 digits exactly, and these powers of ten as well. So the division below is
    // the only step that rounds, and the result is the same as that of strtod().
    static const double TENS[] = {1e0, 1e1, 1e2,  1e3,  1e4,  1e5,  1e6,  1e7,
                                  1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15};
    enum { MAX_DIGITS = COUNT(TENS) - 1 };
    const char *c = *s == '-' ? s + 1 : s;
    u64 digits = 0;
    size_t count = 0, decimals = 0;
    for (; is_digit((u8)*c) && count <= MAX_DIGITS; c++, count++)
        digits = digits * 10 + (u64)(*c - '0');
    if (count && c[0] == '.' && is_digit((u8)c[1])) {
        c++;
        for (; is_digit((u8)*c) && count <= MAX_DIGITS; c++, count++, decimals++)
            digits = digits * 10 + (u64)(*c - '0');
    }
    // An exponent, "0x10", "1.": rare enough to leave them to the C library. The program never
    // calls setlocale(), so that too expects a decimal point.
    int next = to_lower(*c);
    bool goes_on = is_digit(next) || next == '.' || (next >= 'a' && next <= 'z');
    if (!count || count > MAX_DIGITS || goes_on) return strtod(s, end);
    double value = (double)digits / TENS[decimals];
    *end = (char *)c;
    return *s == '-' ? -value : value;
}

bool parse_double(const char *s, double *out) {
    if (!*s || is_space((u8)*s)) return false;
    char *end;
    double value = read_double(s, &end);
    if (*end) return false;
    *out = value;
    return true;
}
