// Text to a JSON tree. What is wrong, and the line and column it is reported at, are the same as
// serde_json's.
#include "json.h"
#include "buf.h"
#include "number.h"
#include "text.h"
#include "utf8.h"
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_DEPTH = 127 };

typedef struct {
    Arena *arena;
    // The next character to read.
    const char *at;
    const char *problem;
    // Just behind the character that is wrong. The position is counted from the start of the text
    // up to here.
    const char *problem_end;
} Parser;

static const char EOF_IN_VALUE[] = "EOF while parsing a value";
static const char EOF_IN_STRING[] = "EOF while parsing a string";
static const char EOF_IN_ARRAY[] = "EOF while parsing a list";
static const char EOF_IN_OBJECT[] = "EOF while parsing an object";

// Notes what is wrong with the character at `where`, which may also be the end of the text.
// Returns NULL, which serves as false too.
static void *wrong(Parser *p, const char *where, const char *problem) {
    p->problem = problem;
    p->problem_end = *where ? where + 1 : where;
    return NULL;
}

// The same, with words of its own for the end of the text.
static void *wrong_or_eof(Parser *p, const char *where, const char *problem, const char *eof) {
    return wrong(p, where, *where ? problem : eof);
}

static void skip_space(Parser *p) {
    while (*p->at == ' ' || *p->at == '\t' || *p->at == '\n' || *p->at == '\r')
        p->at++;
}

// ---- strings

// The four digits of a \u escape. On success the parser is behind them.
static bool read_hex4(Parser *p, u32 *out) {
    const char *digits = p->at;
    size_t len = strnlen(digits, 4);
    if (len < 4) return wrong(p, digits + len, EOF_IN_STRING);
    *out = 0;
    for (int i = 0; i < 4; i++) {
        int digit = hex_digit((u8)digits[i]);
        if (digit < 0) return wrong(p, digits + 3, "invalid escape");
        *out = *out << 4 | (u32)digit;
    }
    p->at += 4;
    return true;
}

// What follows a "\u". A character that UTF-16 needs two units for is written as two escapes.
static bool read_unicode_escape(Parser *p, Buf *out) {
    static const char LONE[] = "lone leading surrogate in hex escape";
    static const char CUT_SHORT[] = "unexpected end of hex escape";
    u32 character, low;
    if (!read_hex4(p, &character)) return false;
    if (character >= 0xDC00 && character < 0xE000) return wrong(p, p->at - 1, LONE);
    if (character >= 0xD800 && character < 0xDC00) {
        if (p->at[0] != '\\') return wrong_or_eof(p, p->at, CUT_SHORT, EOF_IN_STRING);
        if (p->at[1] != 'u') return wrong_or_eof(p, p->at + 1, CUT_SHORT, EOF_IN_STRING);
        p->at += 2;
        if (!read_hex4(p, &low)) return false;
        if (low < 0xDC00 || low >= 0xE000) return wrong(p, p->at - 1, LONE);
        character = 0x10000 + ((character - 0xD800) << 10) + (low - 0xDC00);
    }
    // Our strings cannot hold U+0000.
    if (!character) character = UTF8_REPLACEMENT;
    char encoded[4];
    buf_putn(out, encoded, (size_t)utf8_put(encoded, character));
    return true;
}

// What follows a backslash.
static bool read_escape(Parser *p, Buf *out) {
    static const char LETTER[] = "\"\\/bfnrt", MEANING[] = "\"\\/\b\f\n\r\t";
    char c = *p->at;
    const char *letter = c ? strchr(LETTER, c) : NULL;
    if (letter) {
        buf_putc(out, MEANING[letter - LETTER]);
        p->at++;
        return true;
    }
    if (c != 'u') return wrong_or_eof(p, p->at, "invalid escape", EOF_IN_STRING);
    p->at++;
    return read_unicode_escape(p, out);
}

// The length of what stands for itself: up to a quote, an escape or something that is not allowed.
static size_t plain_length(const char *s) {
    size_t n = 0;
    while ((u8)s[n] >= 0x20 && s[n] != '"' && s[n] != '\\')
        n++;
    return n;
}

// The parser is at the opening quote. NULL if something is wrong.
static char *parse_string(Parser *p) {
    p->at++;
    size_t plain = plain_length(p->at);
    // The usual case has no escapes.
    if (p->at[plain] == '"') {
        char *s = str_dupn(p->arena, p->at, plain);
        p->at += plain + 1;
        return s;
    }
    Buf text = {.arena = p->arena};
    for (;;) {
        buf_putn(&text, p->at, plain);
        p->at += plain;
        if (*p->at == '"') break;
        if (*p->at != '\\')
            return wrong_or_eof(p, p->at,
                                "control character (\\u0000-\\u001F) found while parsing a string",
                                EOF_IN_STRING);
        p->at++;
        if (!read_escape(p, &text)) return NULL;
        plain = plain_length(p->at);
    }
    p->at++;
    return buf_str(&text);
}

static Json *parse_string_value(Parser *p) {
    const char *s = parse_string(p);
    if (!s) return NULL;
    // json_new_str() would copy it once more.
    Json *j = NEW(p->arena, Json);
    j->kind = JSON_STRING;
    j->s = s;
    return j;
}

// ---- numbers and words

// Moves over at least one digit.
static bool skip_digits(Parser *p) {
    if (!is_digit((u8)*p->at)) return wrong_or_eof(p, p->at, "invalid number", EOF_IN_VALUE);
    while (is_digit((u8)*p->at))
        p->at++;
    return true;
}

static Json *parse_numeral(Parser *p) {
    const char *start = p->at;
    bool is_whole = true;
    if (*p->at == '-') p->at++;
    if (p->at[0] == '0' && is_digit((u8)p->at[1])) return wrong(p, p->at + 1, "invalid number");
    if (!skip_digits(p)) return NULL;
    if (*p->at == '.') {
        is_whole = false;
        p->at++;
        if (!skip_digits(p)) return NULL;
    }
    if (*p->at == 'e' || *p->at == 'E') {
        is_whole = false;
        p->at++;
        if (*p->at == '+' || *p->at == '-') p->at++;
        if (!skip_digits(p)) return NULL;
    }
    if (is_whole) {
        errno = 0;
        i64 whole = strtoll(start, NULL, 10);
        if (!errno) return json_new_int(p->arena, whole);
        // Too large for that, so it becomes a double.
    }
    char *end;
    double value = read_double(start, &end);
    if (!isfinite(value)) return wrong(p, p->at - 1, "number out of range");
    return json_new_double(p->arena, value);
}

static bool skip_word(Parser *p, const char *word) {
    for (; *word; word++, p->at++)
        if (*p->at != *word) return wrong_or_eof(p, p->at, "expected ident", EOF_IN_VALUE);
    return true;
}

// ---- arrays, objects and values of any kind

static Json *parse_value(Parser *p, int depth);

static Json *parse_array(Parser *p, int depth) {
    Json *array = json_array(p->arena);
    p->at++;
    skip_space(p);
    if (!*p->at) return wrong(p, p->at, EOF_IN_ARRAY);
    while (*p->at != ']') {
        if (array->count) {
            if (*p->at != ',') return wrong_or_eof(p, p->at, "expected `,` or `]`", EOF_IN_ARRAY);
            p->at++;
            skip_space(p);
            if (*p->at == ']') return wrong(p, p->at, "trailing comma");
        }
        Json *item = parse_value(p, depth);
        if (!item) return NULL;
        json_add(array, item);
        skip_space(p);
    }
    p->at++;
    return array;
}

static bool parse_member(Parser *p, Json *object, int depth) {
    char *key = parse_string(p);
    if (!key) return false;
    skip_space(p);
    if (*p->at != ':') return wrong_or_eof(p, p->at, "expected `:`", EOF_IN_OBJECT);
    p->at++;
    Json *value = parse_value(p, depth);
    if (!value) return false;
    json_set(object, key, value);
    return true;
}

static Json *parse_object(Parser *p, int depth) {
    static const char NO_KEY[] = "key must be a string";
    Json *object = json_object(p->arena);
    p->at++;
    skip_space(p);
    if (*p->at != '}' && *p->at != '"') return wrong_or_eof(p, p->at, NO_KEY, EOF_IN_OBJECT);
    while (*p->at != '}') {
        if (object->count) {
            if (*p->at != ',') return wrong_or_eof(p, p->at, "expected `,` or `}`", EOF_IN_OBJECT);
            p->at++;
            skip_space(p);
            if (*p->at == '}') return wrong(p, p->at, "trailing comma");
            if (*p->at != '"') return wrong_or_eof(p, p->at, NO_KEY, EOF_IN_VALUE);
        }
        if (!parse_member(p, object, depth)) return NULL;
        skip_space(p);
    }
    p->at++;
    return object;
}

// `depth` is the number of arrays and objects around this value.
static Json *parse_value(Parser *p, int depth) {
    skip_space(p);
    char c = *p->at;
    if ((c == '{' || c == '[') && depth == MAX_DEPTH)
        return wrong(p, p->at, "recursion limit exceeded");
    switch (c) {
    case '{': return parse_object(p, depth + 1);
    case '[': return parse_array(p, depth + 1);
    case '"': return parse_string_value(p);
    case 't': return skip_word(p, "true") ? json_new_bool(p->arena, true) : NULL;
    case 'f': return skip_word(p, "false") ? json_new_bool(p->arena, false) : NULL;
    case 'n': return skip_word(p, "null") ? json_null(p->arena) : NULL;
    case '-': return parse_numeral(p);
    }
    if (is_digit((u8)c)) return parse_numeral(p);
    return wrong_or_eof(p, p->at, "expected value", EOF_IN_VALUE);
}

static void explain(const Parser *p, const char *text, Err *err) {
    int line = 1, column = 0;
    for (const char *c = text; c < p->problem_end; c++) {
        column++;
        if (*c == '\n') {
            line++;
            column = 0;
        }
    }
    fail(err, "%s at line %d column %d", p->problem, line, column);
}

Json *json_parse(Arena *a, const char *text, Err *err) {
    Parser p = {.arena = a, .at = text};
    Json *j = parse_value(&p, 0);
    if (j) {
        skip_space(&p);
        if (*p.at) j = wrong(&p, p.at, "trailing characters");
    }
    if (!j) explain(&p, text, err);
    return j;
}
