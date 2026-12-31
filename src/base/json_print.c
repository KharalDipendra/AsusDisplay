#include "json.h"
#include "buf.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put_string(Buf *b, const char *s) {
    static const char SPECIAL[] = "\"\\\b\f\n\r\t", LETTER[] = "\"\\bfnrt";
    buf_putc(b, '"');
    // What needs no escape is copied in one piece, from `start` to `s`.
    const char *start = s;
    for (;; s++) {
        u8 c = (u8)*s;
        if (c >= 0x20 && c != '"' && c != '\\') continue;
        buf_putn(b, start, (size_t)(s - start));
        if (!c) break;
        start = s + 1;
        const char *special = strchr(SPECIAL, c);
        if (special) {
            buf_putc(b, '\\');
            buf_putc(b, LETTER[special - SPECIAL]);
        } else {
            buf_fmt(b, "\\u%04x", c);
        }
    }
    buf_putc(b, '"');
}

// The shortest decimal that reads back as the same double, laid out like serde_json does it: 1.0,
// 0.25, 1e+16, 1.5e-7.
static void put_double(Buf *b, double d) {
    if (!isfinite(d)) {
        buf_puts(b, "null");
        return;
    }
    // 17 digits are enough for any double.
    char text[40];
    int digits = 1;
    for (; digits <= 17; digits++) {
        snprintf(text, sizeof text, "%.*e", digits - 1, d);
        if (strtod(text, NULL) == d) break;
    }
    char *mark = strchr(text, 'e');
    int exponent = atoi(mark + 1);
    if (exponent >= -5 && exponent < 16) {
        int decimals = MAX(digits - 1 - exponent, 1);
        buf_fmt(b, "%.*f", decimals, d);
        return;
    }
    *mark = 0;
    buf_fmt(b, "%se%+d", text, exponent);
}

static void put_new_line(Buf *b, int depth) {
    buf_putc(b, '\n');
    for (int i = 0; i < depth; i++)
        buf_puts(b, "  ");
}

static void put_value(Buf *b, const Json *j, bool pretty, int depth);

static void put_elements(Buf *b, const Json *parent, bool pretty, int depth) {
    JSON_EACH (item, parent) {
        if (item != parent->child) buf_putc(b, ',');
        if (pretty) put_new_line(b, depth + 1);
        if (parent->kind == JSON_OBJECT) {
            put_string(b, item->key);
            buf_puts(b, pretty ? ": " : ":");
        }
        put_value(b, item, pretty, depth + 1);
    }
    if (pretty && parent->child) put_new_line(b, depth);
}

static void put_value(Buf *b, const Json *j, bool pretty, int depth) {
    switch (j->kind) {
    case JSON_NULL: buf_puts(b, "null"); break;
    case JSON_BOOL: buf_puts(b, j->b ? "true" : "false"); break;
    case JSON_INT: buf_fmt(b, "%lld", (long long)j->i); break;
    case JSON_DOUBLE: put_double(b, j->d); break;
    case JSON_STRING: put_string(b, j->s); break;
    case JSON_ARRAY:
        buf_putc(b, '[');
        put_elements(b, j, pretty, depth);
        buf_putc(b, ']');
        break;
    case JSON_OBJECT:
        buf_putc(b, '{');
        put_elements(b, j, pretty, depth);
        buf_putc(b, '}');
        break;
    }
}

char *json_text(Arena *a, const Json *j, bool pretty) {
    Buf b = {.arena = a};
    put_value(&b, j, pretty, 0);
    return buf_str(&b);
}
