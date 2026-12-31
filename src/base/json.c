#include "json.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// ---------------------------------------------------------------- parsing

typedef struct { Arena *arena; const char *p, *start; const char *problem; } Parser;

static void skip_space(Parser *p) { while (*p->p == ' ' || *p->p == '\t' || *p->p == '\n' || *p->p == '\r') p->p++; }
static Json *syntax(Parser *p, const char *problem) { if (!p->problem) p->problem = problem; return NULL; }
static Json *node(Arena *a, JsonKind kind) { Json *j = NEW(a, Json); j->kind = kind; return j; }

static bool hex4(const char *s, u32 *out) {
    *out = 0;
    for (int i = 0; i < 4; i++) {
        int c = to_lower((u8)s[i]);
        if (!is_digit(c) && !(c >= 'a' && c <= 'f')) return false;
        *out = *out << 4 | (u32)(is_digit(c) ? c - '0' : c - 'a' + 10);
    }
    return true;
}

static char *parse_string(Parser *p) {
    const char *s = ++p->p;
    size_t plain = strcspn(s, "\"\\\x01\x02\x03\x04\x05\x06\x07\x08\t\n\x0b\x0c\r\x0e\x0f\x10\x11\x12\x13\x14\x15\x16\x17\x18\x19\x1a\x1b\x1c\x1d\x1e\x1f");
    if (s[plain] == '"') { p->p = s + plain + 1; return str_dupn(p->arena, s, plain); }  // the usual case: no escapes
    Buf b = {.arena = p->arena};
    for (;; s++) {
        u8 c = (u8)*s;
        if (c == '"') { p->p = s + 1; return buf_str(&b); }
        if (c < 0x20) { p->p = s; syntax(p, c ? "control character in string" : "unterminated string"); return NULL; }
        if (c != '\\') { buf_putc(&b, (char)c); continue; }
        static const char from[] = "\"\\/bfnrt", to[] = "\"\\/\b\f\n\r\t";
        const char *hit = *++s ? strchr(from, *s) : NULL;
        if (hit) { buf_putc(&b, to[hit - from]); continue; }
        u32 cp, low;
        if (*s != 'u' || !hex4(s + 1, &cp)) { p->p = s; syntax(p, "invalid escape"); return NULL; }
        s += 4;
        if (cp >= 0xD800 && cp < 0xDC00 && s[1] == '\\' && s[2] == 'u' && hex4(s + 3, &low) && low >= 0xDC00 && low < 0xE000) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
            s += 6;
        } else if (cp >= 0xD800 && cp < 0xE000) { p->p = s; syntax(p, "lone surrogate in string"); return NULL; }
        char utf8[4];
        buf_putn(&b, utf8, (size_t)utf8_put(utf8, cp ? cp : 0xFFFD));  // C strings cannot hold U+0000
    }
}

static Json *parse_num(Parser *p) {
    const char *s = p->p, *c = s;
    if (*c == '-') c++;
    if (*c == '0') c++;
    else if (is_digit((u8)*c)) while (is_digit((u8)*c)) c++;
    else return syntax(p, "invalid number");
    bool real = false;
    if (*c == '.') {
        if (!is_digit((u8)*++c)) return syntax(p, "invalid number");
        while (is_digit((u8)*c)) c++;
        real = true;
    }
    if (*c == 'e' || *c == 'E') {
        c++;
        if (*c == '+' || *c == '-') c++;
        if (!is_digit((u8)*c)) return syntax(p, "invalid number");
        while (is_digit((u8)*c)) c++;
        real = true;
    }
    p->p = c;
    char *text = str_dupn(p->arena, s, (size_t)(c - s));
    i64 i;
    if (!real && parse_number(text, &i)) return json_new_int(p->arena, i);
    double d = strtod(text, NULL);
    return isfinite(d) ? json_new_double(p->arena, d) : syntax(p, "number out of range");
}

static Json *parse_value(Parser *p, int depth) {
    if (depth > 128) return syntax(p, "recursion limit exceeded");
    skip_space(p);
    char c = *p->p;
    if (c == '"') { char *s = parse_string(p); return s ? json_new_str(p->arena, s) : NULL; }
    if (c == '{' || c == '[') {
        bool object = c == '{';
        char end = object ? '}' : ']';
        Json *j = node(p->arena, object ? JSON_OBJECT : JSON_ARRAY);
        p->p++;
        skip_space(p);
        if (*p->p == end) { p->p++; return j; }
        for (;;) {
            char *key = NULL;
            skip_space(p);
            if (object) {
                if (*p->p != '"') return syntax(p, "key must be a string");
                if (!(key = parse_string(p))) return NULL;
                skip_space(p);
                if (*p->p != ':') return syntax(p, "expected `:`");
                p->p++;
            }
            Json *item = parse_value(p, depth + 1);
            if (!item) return NULL;
            if (object) json_set(j, key, item); else json_add(j, item);
            skip_space(p);
            if (*p->p == end) { p->p++; return j; }
            if (*p->p != ',') return syntax(p, "expected `,` or end of list");
            p->p++;
        }
    }
    if (str_starts(p->p, "true")) { p->p += 4; return json_new_bool(p->arena, true); }
    if (str_starts(p->p, "false")) { p->p += 5; return json_new_bool(p->arena, false); }
    if (str_starts(p->p, "null")) { p->p += 4; return json_null(p->arena); }
    return c == '-' || is_digit((u8)c) ? parse_num(p) : syntax(p, c ? "expected value" : "EOF while parsing a value");
}

Json *json_parse(Arena *a, const char *text, Err *err) {
    Parser p = {.arena = a, .p = text, .start = text};
    Json *j = parse_value(&p, 0);
    if (j) { skip_space(&p); if (*p.p) j = syntax(&p, "trailing characters"); }
    if (j) return j;
    int line = 1, column = 0;
    for (const char *c = text; c < p.p && *c; c++) { column++; if (*c == '\n') { line++; column = 0; } }
    if (*p.p) column++;  // the character it stopped at
    fail(err, "%s at line %d column %d", p.problem ? p.problem : "invalid JSON", line, column);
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
