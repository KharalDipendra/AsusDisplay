#include "json.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// ---------------------------------------------------------------- parsing

// Problems and the place they are reported at are the same as serde_json's, down to the column.
typedef struct { Arena *arena; const char *p; const char *problem, *problem_end; } Parser;

static void skip_space(Parser *p) { while (*p->p == ' ' || *p->p == '\t' || *p->p == '\n' || *p->p == '\r') p->p++; }
static Json *node(Arena *a, JsonKind kind) { Json *j = NEW(a, Json); j->kind = kind; return j; }

// `at` is the character that is wrong, or the end of the text.
static void *wrong(Parser *p, const char *at, const char *problem) {
    p->problem = problem;
    p->problem_end = *at ? at + 1 : at;
    return NULL;
}
static void *wrong_or_eof(Parser *p, const char *at, const char *problem, const char *eof) { return wrong(p, at, *at ? problem : eof); }

static const char IN_VALUE[] = "EOF while parsing a value", IN_STRING[] = "EOF while parsing a string";
static const char IN_LIST[] = "EOF while parsing a list", IN_OBJECT[] = "EOF while parsing an object";

static bool hex4(Parser *p, const char *s, u32 *out) {
    if (strnlen(s, 4) < 4) return wrong(p, s + strlen(s), IN_STRING);
    *out = 0;
    for (int i = 0; i < 4; i++) {
        int c = to_lower((u8)s[i]);
        if (!is_digit(c) && !(c >= 'a' && c <= 'f')) return wrong(p, s + 3, "invalid escape");
        *out = *out << 4 | (u32)(is_digit(c) ? c - '0' : c - 'a' + 10);
    }
    return true;
}
// `s` is behind the "\u". Returns the last character of the escape, which may be a pair of them, or NULL.
static const char *unicode_escape(Parser *p, const char *s, Buf *out) {
    static const char LONE[] = "lone leading surrogate in hex escape", CUT[] = "unexpected end of hex escape";
    u32 cp, low;
    if (!hex4(p, s, &cp)) return NULL;
    s += 3;
    if (cp >= 0xDC00 && cp < 0xE000) return wrong(p, s, LONE);
    if (cp >= 0xD800 && cp < 0xDC00) {
        if (s[1] != '\\') return wrong_or_eof(p, s + 1, CUT, IN_STRING);
        if (s[2] != 'u') return wrong_or_eof(p, s + 2, CUT, IN_STRING);
        if (!hex4(p, s + 3, &low)) return NULL;
        s += 6;
        if (low < 0xDC00 || low >= 0xE000) return wrong(p, s, LONE);
        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
    }
    char utf8[4];
    buf_putn(out, utf8, (size_t)utf8_put(utf8, cp ? cp : 0xFFFD));  // C strings cannot hold U+0000
    return s;
}

static char *parse_string(Parser *p) {
    const char *s = ++p->p;
    size_t plain = 0;
    while ((u8)s[plain] >= 0x20 && s[plain] != '"' && s[plain] != '\\') plain++;
    if (s[plain] == '"') { p->p = s + plain + 1; return str_dupn(p->arena, s, plain); }  // the usual case: no escapes
    Buf b = {.arena = p->arena};
    for (;; s++) {
        u8 c = (u8)*s;
        if (c == '"') { p->p = s + 1; return buf_str(&b); }
        if (c < 0x20) return wrong_or_eof(p, s, "control character (\\u0000-\\u001F) found while parsing a string", IN_STRING);
        if (c != '\\') { buf_putc(&b, (char)c); continue; }
        static const char from[] = "\"\\/bfnrt", to[] = "\"\\/\b\f\n\r\t";
        const char *hit = *++s ? strchr(from, *s) : NULL;
        if (hit) { buf_putc(&b, to[hit - from]); continue; }
        if (*s != 'u') return wrong_or_eof(p, s, "invalid escape", IN_STRING);
        if (!(s = unicode_escape(p, s + 1, &b))) return NULL;
    }
}

static Json *parse_text(Parser *p) {
    char *s = parse_string(p);
    if (!s) return NULL;
    Json *j = node(p->arena, JSON_STRING);
    j->s = s;
    return j;
}

static const char *skip_digits(const char *s) { while (is_digit((u8)*s)) s++; return s; }
static Json *parse_num(Parser *p) {
    static const char BAD[] = "invalid number";
    const char *s = p->p, *c = s;
    if (*c == '-') c++;
    if (!is_digit((u8)*c)) return wrong_or_eof(p, c, BAD, IN_VALUE);
    if (*c == '0' && is_digit((u8)c[1])) return wrong(p, c + 1, BAD);
    c = skip_digits(c);
    bool real = false;
    if (*c == '.') {
        if (!is_digit((u8)*++c)) return wrong_or_eof(p, c, BAD, IN_VALUE);
        c = skip_digits(c);
        real = true;
    }
    if (*c == 'e' || *c == 'E') {
        c++;
        if (*c == '+' || *c == '-') c++;
        if (!is_digit((u8)*c)) return wrong_or_eof(p, c, BAD, IN_VALUE);
        c = skip_digits(c);
        real = true;
    }
    p->p = c;
    errno = 0;
    i64 i = real ? 0 : strtoll(s, NULL, 10);
    if (!real && !errno) return json_new_int(p->arena, i);
    char *end;
    double d = read_double(s, &end);
    return isfinite(d) ? json_new_double(p->arena, d) : wrong(p, c - 1, "number out of range");
}

static bool parse_word(Parser *p, const char *word) {
    for (; *word; word++, p->p++) if (*p->p != *word) return wrong_or_eof(p, p->p, "expected ident", IN_VALUE);
    return true;
}

static Json *parse_value(Parser *p, int depth);
static Json *parse_array(Parser *p, int depth) {
    Json *list = node(p->arena, JSON_ARRAY);
    p->p++;
    for (;;) {
        skip_space(p);
        if (*p->p == ']') break;
        if (list->count) {
            if (*p->p != ',') return wrong_or_eof(p, p->p, "expected `,` or `]`", IN_LIST);
            p->p++;
            skip_space(p);
            if (*p->p == ']') return wrong(p, p->p, "trailing comma");
        } else if (!*p->p) {
            return wrong(p, p->p, IN_LIST);
        }
        Json *item = parse_value(p, depth);
        if (!item) return NULL;
        json_add(list, item);
    }
    p->p++;
    return list;
}
static Json *parse_object(Parser *p, int depth) {
    Json *object = node(p->arena, JSON_OBJECT);
    p->p++;
    for (;;) {
        skip_space(p);
        if (*p->p == '}') break;
        const char *eof = IN_OBJECT;
        if (object->count) {
            if (*p->p != ',') return wrong_or_eof(p, p->p, "expected `,` or `}`", IN_OBJECT);
            p->p++;
            skip_space(p);
            if (*p->p == '}') return wrong(p, p->p, "trailing comma");
            eof = IN_VALUE;
        }
        if (*p->p != '"') return wrong_or_eof(p, p->p, "key must be a string", eof);
        char *key = parse_string(p);
        if (!key) return NULL;
        skip_space(p);
        if (*p->p != ':') return wrong_or_eof(p, p->p, "expected `:`", IN_OBJECT);
        p->p++;
        Json *value = parse_value(p, depth);
        if (!value) return NULL;
        json_set(object, key, value);
    }
    p->p++;
    return object;
}

static Json *parse_value(Parser *p, int depth) {
    skip_space(p);
    char c = *p->p;
    if ((c == '{' || c == '[') && depth == 127) return wrong(p, p->p, "recursion limit exceeded");
    switch (c) {
    case '{': return parse_object(p, depth + 1);
    case '[': return parse_array(p, depth + 1);
    case '"': return parse_text(p);
    case 't': return parse_word(p, "true") ? json_new_bool(p->arena, true) : NULL;
    case 'f': return parse_word(p, "false") ? json_new_bool(p->arena, false) : NULL;
    case 'n': return parse_word(p, "null") ? json_null(p->arena) : NULL;
    default: return c == '-' || is_digit((u8)c) ? parse_num(p) : wrong_or_eof(p, p->p, "expected value", IN_VALUE);
    }
}

Json *json_parse(Arena *a, const char *text, Err *err) {
    Parser p = {.arena = a, .p = text};
    Json *j = parse_value(&p, 0);
    if (j) skip_space(&p);
    if (j && !*p.p) return j;
    if (j) wrong(&p, p.p, "trailing characters");
    int line = 1, column = 0;
    for (const char *c = text; c < p.problem_end; c++) {
        column++;
        if (*c == '\n') { line++; column = 0; }
    }
    fail(err, "%s at line %d column %d", p.problem, line, column);
    return NULL;
}

// ---------------------------------------------------------------- reading

Json *json_get(const Json *object, const char *key) {
    if (json_is(object, JSON_OBJECT)) JSON_EACH(item, object) if (strcmp(item->key, key) == 0) return item;
    return NULL;
}
const char *json_str(const Json *j, const char *fallback) { return json_is(j, JSON_STRING) ? j->s : fallback; }
i64 json_int(const Json *j, i64 fallback) { return json_is(j, JSON_INT) ? j->i : fallback; }
double json_double(const Json *j, double fallback) { return json_is(j, JSON_DOUBLE) ? j->d : json_is(j, JSON_INT) ? (double)j->i : fallback; }
bool json_bool(const Json *j, bool fallback) { return json_is(j, JSON_BOOL) ? j->b : fallback; }

// ---------------------------------------------------------------- building

Json *json_null(Arena *a) { return node(a, JSON_NULL); }
Json *json_new_bool(Arena *a, bool b) { Json *j = node(a, JSON_BOOL); j->b = b; return j; }
Json *json_new_int(Arena *a, i64 i) { Json *j = node(a, JSON_INT); j->i = i; return j; }
Json *json_new_double(Arena *a, double d) { Json *j = node(a, JSON_DOUBLE); j->d = d; return j; }
Json *json_new_str(Arena *a, const char *s) {
    if (!s) return json_null(a);
    Json *j = node(a, JSON_STRING);
    j->s = str_dup(a, s);
    return j;
}
Json *json_array(Arena *a) { return node(a, JSON_ARRAY); }
Json *json_object(Arena *a) { return node(a, JSON_OBJECT); }

void json_add(Json *array, Json *item) {
    item->next = NULL;
    if (array->last) array->last->next = item; else array->child = item;
    array->last = item;
    array->count++;
}
void json_set(Json *object, const char *key, Json *value) {
    value->key = key;
    Json *before = NULL;
    JSON_EACH(item, object) {
        if (strcmp(item->key, key) == 0) {
            value->next = item->next;
            if (before) before->next = value; else object->child = value;
            if (object->last == item) object->last = value;
            return;
        }
        before = item;
    }
    json_add(object, value);
}
bool json_remove(Json *object, const char *key) {
    Json *before = NULL;
    JSON_EACH(item, object) {
        if (strcmp(item->key, key) == 0) {
            if (before) before->next = item->next; else object->child = item->next;
            if (object->last == item) object->last = before;
            object->count--;
            return true;
        }
        before = item;
    }
    return false;
}
void json_sort(Json *object) {
    Json *sorted = NULL, *next;
    for (Json *item = object->child; item; item = next) {
        next = item->next;
        Json **at = &sorted;
        while (*at && strcmp((*at)->key, item->key) < 0) at = &(*at)->next;
        item->next = *at;
        *at = item;
    }
    object->child = object->last = sorted;
    while (object->last && object->last->next) object->last = object->last->next;
}
Json *json_copy(Arena *a, const Json *j) {
    Json *c = node(a, j->kind);
    if (j->kind == JSON_STRING) c->s = str_dup(a, j->s);
    else if (j->kind == JSON_ARRAY || j->kind == JSON_OBJECT) JSON_EACH(item, j) {
        Json *copy = json_copy(a, item);
        copy->key = str_dup(a, item->key);
        json_add(c, copy);
    } else c->i = j->i;
    if (j->kind == JSON_BOOL) c->b = j->b;
    if (j->kind == JSON_DOUBLE) c->d = j->d;
    return c;
}

// ---------------------------------------------------------------- printing

void json_write_string(Buf *b, const char *s) {
    buf_putc(b, '"');
    for (const char *run = s;; s++) {
        u8 c = (u8)*s;
        if (c >= 0x20 && c != '"' && c != '\\') continue;
        buf_putn(b, run, (size_t)(s - run));
        run = s + 1;
        if (!c) break;
        static const char from[] = "\"\\\b\f\n\r\t", to[] = "\"\\bfnrt";
        const char *hit = strchr(from, c);
        if (hit) { buf_putc(b, '\\'); buf_putc(b, to[hit - from]); }
        else buf_fmt(b, "\\u%04x", c);
    }
    buf_putc(b, '"');
}

// The shortest decimal that reads back as the same double, laid out like serde_json: 1.0, 0.25, 1e16, 1.5e-7.
void json_write_double(Buf *b, double d) {
    if (!isfinite(d)) { buf_puts(b, "null"); return; }
    char sci[40];
    int digits = 1;
    do snprintf(sci, sizeof sci, "%.*e", digits - 1, d); while (strtod(sci, NULL) != d && ++digits <= 17);
    int exp = atoi(strchr(sci, 'e') + 1);
    if (exp >= -5 && exp < 16) {
        char plain[64];
        snprintf(plain, sizeof plain, "%.*f", MAX(digits - 1 - exp, 1), d);
        buf_puts(b, plain);
        return;
    }
    *strchr(sci, 'e') = 0;
    buf_fmt(b, "%se%+d", sci, exp);
}

static void write_value(Buf *b, const Json *j, bool pretty, int depth) {
    switch (j->kind) {
    case JSON_NULL: buf_puts(b, "null"); return;
    case JSON_BOOL: buf_puts(b, j->b ? "true" : "false"); return;
    case JSON_INT: buf_fmt(b, "%lld", (long long)j->i); return;
    case JSON_DOUBLE: json_write_double(b, j->d); return;
    case JSON_STRING: json_write_string(b, j->s); return;
    case JSON_ARRAY: case JSON_OBJECT: break;
    }
    bool object = j->kind == JSON_OBJECT;
    buf_putc(b, object ? '{' : '[');
    JSON_EACH(item, j) {
        if (item != j->child) buf_putc(b, ',');
        if (pretty) { buf_putc(b, '\n'); for (int i = 0; i <= depth; i++) buf_puts(b, "  "); }
        if (object) { json_write_string(b, item->key); buf_puts(b, pretty ? ": " : ":"); }
        write_value(b, item, pretty, depth + 1);
    }
    if (pretty && j->child) { buf_putc(b, '\n'); for (int i = 0; i < depth; i++) buf_puts(b, "  "); }
    buf_putc(b, object ? '}' : ']');
}
void json_write(Buf *b, const Json *j, bool pretty) { write_value(b, j, pretty, 0); }
char *json_text(Arena *a, const Json *j, bool pretty) {
    Buf b = {.arena = a};
    json_write(&b, j, pretty);
    return buf_str(&b);
}
