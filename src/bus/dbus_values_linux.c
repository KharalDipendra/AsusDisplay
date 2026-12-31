// See values.h.
#include "dbus_values.h"
#include "base/text.h"
#include "base/wire.h"
#include <string.h>

static size_t align_up(size_t n, size_t to) {
    return (n + to - 1) / to * to;
}

// ---- out

// The next `size` bytes, with zeros before them up to a multiple of `align`.
static u8 *extend(BusWriter *w, size_t align, size_t size) {
    size_t gap = align_up(w->end, align) - w->end;
    u8 *p = bytes_room(w, gap + size);
    memset(p, 0, gap);
    w->end += gap + size;
    return p + gap;
}

void put_byte(BusWriter *w, u8 v) {
    *extend(w, 1, 1) = v;
}

void put_u32(BusWriter *w, u32 v) {
    memcpy(extend(w, 4, 4), &v, 4);
}

// The length doesn't count the NUL that follows.
void put_text(BusWriter *w, const char *s) {
    size_t len = strlen(s);
    put_u32(w, (u32)len);
    bytes_put(w, s, len + 1);
}

void put_signature(BusWriter *w, const char *s) {
    size_t len = strlen(s);
    put_byte(w, (u8)len);
    bytes_put(w, s, len + 1);
}

void put_struct(BusWriter *w) {
    extend(w, 8, 0);
}

// An array starts with its length in bytes, which doesn't count what is skipped before the first
// element.
BusArray put_array(BusWriter *w, size_t element_align) {
    put_u32(w, 0);
    size_t length_at = w->end - 4;
    extend(w, element_align, 0);
    return (BusArray){.length_at = length_at, .first = w->end};
}

void put_array_end(BusWriter *w, BusArray a) {
    u32 length = (u32)(w->end - a.first);
    memcpy(w->at + a.length_at, &length, 4);
}

void put_variant_text(BusWriter *w, const char *signature, const char *s) {
    put_signature(w, signature);
    put_text(w, s);
}

void put_variant_u32(BusWriter *w, const char *signature, u32 v) {
    put_signature(w, signature);
    put_u32(w, v);
}

void put_entry_text(BusWriter *w, const char *key, const char *value) {
    put_struct(w);
    put_text(w, key);
    put_variant_text(w, "s", value);
}

void put_entry_u32(BusWriter *w, const char *key, const char *signature, u32 v) {
    put_struct(w);
    put_text(w, key);
    put_variant_u32(w, signature, v);
}

// ---- types

// Arrays and structs inside one another, and variants too.
enum { DEEPEST = 32 };

// 0 for types whose values differ in size.
static size_t fixed_size(char type) {
    switch (type) {
    case 'y': return 1;
    case 'n':
    case 'q': return 2;
    case 'b':
    case 'i':
    case 'u':
    case 'h': return 4;
    case 'x':
    case 't':
    case 'd': return 8;
    default: return 0;
    }
}

static size_t alignment(char type) {
    switch (type) {
    case '(':
    case '{': return 8;
    case 's':
    case 'o':
    case 'a': return 4;
    case 'g':
    case 'v': return 1;
    default: return MAX(fixed_size(type), (size_t)1);
    }
}

// Of the one complete type that a signature starts with; 0 when it isn't valid.
static size_t type_length(const char *s, int depth) {
    if (depth > DEEPEST || !*s) return 0;
    if (fixed_size(*s) || strchr("sogv", *s)) return 1;
    if (*s == 'a') {
        size_t element = type_length(s + 1, depth + 1);
        return element ? element + 1 : 0;
    }
    if (*s != '(' && *s != '{') return 0;
    char close = *s == '(' ? ')' : '}';
    size_t at = 1;
    while (s[at] != close) {
        size_t member = type_length(s + at, depth + 1);
        if (!member) return 0;
        at += member;
    }
    // An empty struct isn't allowed.
    return at > 1 ? at + 1 : 0;
}

bool signature_is_valid(const char *signature) {
    while (*signature) {
        size_t len = type_length(signature, 0);
        if (!len) return false;
        signature += len;
    }
    return true;
}

// ---- in

bool reader_is(const BusReader *r, const char *signature) {
    return r->ok && str_eq(r->signature, signature);
}

// The end of a struct takes no space, so it is passed over.
static char next_type(BusReader *r) {
    while (*r->signature == ')' || *r->signature == '}')
        r->signature++;
    if (r->element && r->signature >= r->element_end) return 0;
    return *r->signature;
}

// Goes past the type if it is one of these.
static bool expect(BusReader *r, const char *types) {
    char type = next_type(r);
    if (!r->ok || !type || !strchr(types, type)) {
        r->ok = false;
        return false;
    }
    r->signature++;
    return true;
}

static const u8 *take(BusReader *r, size_t align, size_t size) {
    size_t at = align_up((size_t)(r->at - r->start), align), total = (size_t)(r->end - r->start);
    if (!r->ok || at > total || size > total - at) {
        r->ok = false;
        return NULL;
    }
    r->at = r->start + at + size;
    return r->start + at;
}

u8 read_byte(BusReader *r) {
    const u8 *p = expect(r, "y") ? take(r, 1, 1) : NULL;
    return p ? *p : 0;
}

u32 read_u32(BusReader *r) {
    const u8 *p = expect(r, "uib") ? take(r, 4, 4) : NULL;
    return p ? get32(p) : 0;
}

u64 read_u64(BusReader *r) {
    const u8 *p = expect(r, "t") ? take(r, 8, 8) : NULL;
    u64 v = 0;
    if (p) memcpy(&v, p, sizeof v);
    return v;
}

// There has to be one NUL, at the end.
static const char *take_characters(BusReader *r, size_t len) {
    const u8 *text = take(r, 1, len + 1);
    if (text && !text[len] && !memchr(text, 0, len)) return (const char *)text;
    r->ok = false;
    return "";
}

static const char *take_signature(BusReader *r) {
    const u8 *len = take(r, 1, 1);
    return len ? take_characters(r, *len) : "";
}

const char *read_text_value(BusReader *r) {
    char type = next_type(r);
    if (!expect(r, "sog")) return "";
    if (type == 'g') return take_signature(r);
    const u8 *len = take(r, 4, 4);
    return len ? take_characters(r, get32(len)) : "";
}

bool read_struct(BusReader *r) {
    return expect(r, "({") && take(r, 8, 0);
}

BusReader read_array(BusReader *r) {
    const BusReader failed = {.signature = "", .element = "", .element_end = ""};
    size_t element = next_type(r) == 'a' ? type_length(r->signature + 1, 0) : 0;
    if (!element || !expect(r, "a")) {
        r->ok = false;
        return failed;
    }
    const u8 *len = take(r, 4, 4);
    size_t size = len ? get32(len) : 0;
    const u8 *first = take(r, alignment(*r->signature), 0);
    if (!first || !take(r, 1, size)) return failed;
    BusReader items = {.start = r->start,
                       .at = first,
                       .end = first + size,
                       // read_item() starts by skipping what is left of an element: nothing.
                       .signature = r->signature + element,
                       .element = r->signature,
                       .element_end = r->signature + element,
                       .ok = true};
    r->signature += element;
    return items;
}

static BusReader take_variant(BusReader *r, int depth);

static void skip_value(BusReader *r, int depth) {
    char type = next_type(r);
    size_t size = fixed_size(type);
    if (size) {
        r->signature++;
        take(r, size, size);
    } else if (type == 'a') {
        read_array(r);
    } else if (type == 'v') {
        take_variant(r, depth + 1);
    } else if (type == '(' || type == '{') {
        // Its members come up next.
        read_struct(r);
    } else {
        read_text_value(r);
    }
}

// How long the value is only shows by reading it.
static BusReader take_variant(BusReader *r, int depth) {
    const BusReader failed = {.signature = ""};
    const char *signature = expect(r, "v") ? take_signature(r) : "";
    // One complete type.
    if (!*signature || type_length(signature, 0) != strlen(signature) || depth >= DEEPEST) {
        r->ok = false;
        return failed;
    }
    BusReader value = {
        .start = r->start, .at = r->at, .end = r->end, .signature = signature, .ok = r->ok};
    BusReader rest = value;
    while (rest.ok && next_type(&rest))
        skip_value(&rest, depth);
    r->at = rest.at;
    r->ok = value.ok = rest.ok;
    return value;
}

BusReader read_variant(BusReader *r) {
    return take_variant(r, 0);
}

bool read_item(BusReader *items) {
    while (items->ok && next_type(items))
        skip_value(items, 0);
    if (!items->ok || items->at >= items->end) return false;
    items->signature = items->element;
    return true;
}
