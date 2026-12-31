#include "ddc.h"
#include "base/utf8.h"
#include <math.h>

double sane_sleep_multiplier(double multiplier) {
    if (!isfinite(multiplier) || multiplier <= 0) return 1.0;
    return CLAMP(multiplier, 0.1, 20.0);
}

char *caps_text(Arena *a, u8 *raw, size_t len, bool trim_spaces) {
    while (len && (!raw[len - 1] || (trim_spaces && raw[len - 1] == ' ')))
        len--;
    // 0xFF is not valid UTF-8, so utf8_clean() shows a replacement character in its place.
    for (size_t i = 0; i < len; i++)
        if (!raw[i]) raw[i] = 0xFF;
    return utf8_clean(a, raw, len);
}
