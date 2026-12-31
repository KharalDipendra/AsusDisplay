#include "version_compare.h"
#include "base/text.h"
#include <string.h>

// ---- pieces of text

typedef struct {
    const char *at;
    size_t len;
} Span;

static bool span_number(Span s, u64 *out) {
    *out = 0;
    for (size_t i = 0; i < s.len; i++) {
        if (!is_digit((u8)s.at[i])) return false;
        u64 digit = (u64)(s.at[i] - '0');
        if (*out > (UINT64_MAX - digit) / 10) return false;
        *out = *out * 10 + digit;
    }
    return s.len > 0;
}

// Cuts the text before the next `separator` off the front of `rest`, and the separator with it.
static Span span_take(Span *rest, char separator) {
    const char *hit = rest->len ? memchr(rest->at, separator, rest->len) : NULL;
    if (!hit) {
        Span all = *rest;
        *rest = (Span){all.at + all.len, 0};
        return all;
    }
    Span part = {rest->at, (size_t)(hit - rest->at)};
    *rest = (Span){hit + 1, rest->len - part.len - 1};
    return part;
}

static size_t span_count(Span s, char c) {
    size_t n = 0;
    for (size_t i = 0; i < s.len; i++)
        n += s.at[i] == c;
    return n;
}

// ---- parsing

typedef struct {
    u64 number[3];
    Span prerelease; // "beta.2"; empty for a release
} Version;

// Without white space around it, "v" and build metadata.
static Span version_text(const char *text) {
    while (is_space((u8)*text))
        text++;
    if (*text == 'v' || *text == 'V') text++;
    Span s = {text, strcspn(text, "+")};
    bool has_metadata = text[s.len];
    while (!has_metadata && s.len && is_space((u8)text[s.len - 1]))
        s.len--;
    return s;
}

static bool version_parse(const char *text, Version *out) {
    *out = (Version){0};
    Span rest = version_text(text);
    bool has_prerelease = span_count(rest, '-') > 0;
    Span numbers = span_take(&rest, '-');
    if (has_prerelease && !rest.len) return false; // "1.0.0-"
    out->prerelease = rest;
    size_t dots = span_count(numbers, '.');
    if (dots > 2) return false;
    for (size_t i = 0; i <= dots; i++)
        if (!span_number(span_take(&numbers, '.'), &out->number[i])) return false;
    return true;
}

// ---- comparing

static int compare_u64(u64 a, u64 b) {
    return (a > b) - (a < b);
}

static int compare_text(Span a, Span b) {
    int order = memcmp(a.at, b.at, MIN(a.len, b.len));
    if (order) return (order > 0) - (order < 0);
    return compare_u64(a.len, b.len);
}

static int compare_identifiers(Span a, Span b) {
    u64 a_number, b_number;
    bool a_is_number = span_number(a, &a_number), b_is_number = span_number(b, &b_number);
    if (a_is_number && b_is_number) return compare_u64(a_number, b_number);
    if (a_is_number) return -1; // numbers sort before words
    if (b_is_number) return 1;
    return compare_text(a, b);
}

static int compare_prereleases(Span a, Span b) {
    // A release is newer than its pre-releases.
    if (!a.len || !b.len) return (a.len == 0) - (b.len == 0);
    size_t a_dots = span_count(a, '.'), b_dots = span_count(b, '.');
    for (size_t i = 0; i <= MIN(a_dots, b_dots); i++) {
        int order = compare_identifiers(span_take(&a, '.'), span_take(&b, '.'));
        if (order) return order;
    }
    return compare_u64(a_dots, b_dots);
}

static int compare_versions(const Version *a, const Version *b) {
    for (size_t i = 0; i < COUNT(a->number); i++) {
        int order = compare_u64(a->number[i], b->number[i]);
        if (order) return order;
    }
    return compare_prereleases(a->prerelease, b->prerelease);
}

int version_compare(const char *a, const char *b) {
    Version va, vb;
    bool a_ok = version_parse(a, &va), b_ok = version_parse(b, &vb);
    if (!a_ok || !b_ok) return a_ok - b_ok;
    return compare_versions(&va, &vb);
}

bool version_is_newer(const char *current, const char *latest) {
    Version have, offered;
    if (!version_parse(current, &have) || !version_parse(latest, &offered)) return false;
    return compare_versions(&offered, &have) > 0;
}
