#include "http_parts.h"
#include "base/file.h"
#include "base/text.h"
#include "base/utf8.h"
#include <string.h>

// ---- addresses

static bool is_control_or_space(u32 c) {
    return c <= 0x20 || (c >= 0x7F && c <= 0xA0) || c == 0x1680 || (c >= 0x2000 && c <= 0x200A)
           || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
static bool has_control_or_space(const char *text) {
    for (u32 c; (c = utf8_next(&text));)
        if (is_control_or_space(c)) return true;
    return false;
}

static bool parse_port(const char *text, u16 *port) {
    u32 value = 0;
    if (!*text) return false;
    for (; *text; text++) {
        if (!is_digit(*text) || value > UINT16_MAX) return false;
        value = value * 10 + (u32)(*text - '0');
    }
    *port = (u16)value;
    return value > 0 && value <= UINT16_MAX;
}

// Everything from the first slash, question mark or hash on, without the fragment and always
// starting with a slash.
static const char *request_path(Arena *a, const char *rest) {
    size_t len = strcspn(rest, "#");
    const char *path = str_dupn(a, rest, len);
    return *path == '/' ? path : str_fmt(a, "/%s", path);
}

// "[::1]:8443"
static bool parse_ipv6_host(Arena *a, const char *text, const char *host, Url *out, Err *err) {
    size_t len = strcspn(host + 1, "]");
    const char *after = host + 1 + len;
    if (!*after) return fail(err, "unclosed IPv6 literal in URL: %s", text);
    out->host = str_dupn(a, host + 1, len);
    if (!len || strspn(out->host, "0123456789abcdefABCDEF:.") != len)
        return fail(err, "invalid IPv6 host in URL: %s", text);
    after++;
    if (!*after) return true;
    if (*after != ':') return fail(err, "unexpected chars after IPv6: %s", text);
    return parse_port(after + 1, &out->port) || fail(err, "invalid port in URL: %s", text);
}
// "github.com:443"
static bool parse_named_host(Arena *a, const char *text, const char *host, Url *out, Err *err) {
    if (strpbrk(host, "[]")) return fail(err, "unexpected brackets in host: %s", text);
    const char *colon = strchr(host, ':');
    out->host = str_dupn(a, host, colon ? (size_t)(colon - host) : strlen(host));
    if (!colon) return true;
    if (colon == host || strchr(colon + 1, ':'))
        return fail(err, "invalid host/port in URL: %s", text);
    return parse_port(colon + 1, &out->port) || fail(err, "invalid port in URL: %s", text);
}

bool url_parse(Arena *a, const char *text, Url *out, Err *err) {
    if (has_control_or_space(text))
        return fail(err, "URL contains invalid whitespace or control characters");
    bool https = str_starts(text, "https://");
    if (!https && !str_starts(text, "http://"))
        return fail(err, "unsupported URL scheme: %s", text);
    const char *start = strstr(text, "://") + 3;
    size_t len = strcspn(start, "/?#");
    const char *host = str_dupn(a, start, len);
    if (!len || strchr(host, '@')) return fail(err, "invalid or missing host in URL: %s", text);
    *out = (Url){.https = https, .port = https ? 443 : 80, .path = request_path(a, start + len)};
    return *host == '[' ? parse_ipv6_host(a, text, host, out, err)
                        : parse_named_host(a, text, host, out, err);
}

// ---- headers

// A line break in a name or value would let its text add headers of its own.
bool http_headers_valid(const HttpHeader *headers, size_t count, Err *err) {
    for (const HttpHeader *h = headers; h < headers + count; h++) {
        bool ok = *h->name;
        for (const char *c = h->name; *c; c++)
            if ((u8)*c <= 0x20 || *c == 0x7F || *c == ':') ok = false;
        if (!ok) return fail(err, "invalid HTTP header name: \"%s\"", h->name);
        if (strpbrk(h->value, "\r\n"))
            return fail(err, "invalid HTTP header value for %s", h->name);
    }
    return true;
}

// ---- requests

static bool prepare(Arena *a, HttpRequest *r, Err *err) {
    r->timeout_s = CLAMP(r->timeout_s, 1u, 3600u);
    return url_parse(a, r->text, &r->url, err)
           && http_headers_valid(r->headers, r->header_count, err);
}
static bool is_success(int status) {
    return status >= 200 && status < 300;
}

static char *checked_text(Bytes body, Err *err) {
    const char *text = (const char *)body.ptr, *end = text + body.len, *p = text;
    while (p < end) {
        const char *at = p;
        u32 c = utf8_next(&p);
        if (!c) p++;                              // utf8_next stays on a NUL
        if (c != 0xFFFD || p - at != 1) continue; // a real U+FFFD takes three bytes
        fail(err, "invalid UTF-8 response: invalid utf-8 sequence from index %td", at - text);
        return NULL;
    }
    return (char *)body.ptr;
}

bool http_exists(const char *url, u32 timeout_s) {
    Arena a = {0};
    HttpRequest r = {.method = "HEAD", .text = url, .timeout_s = timeout_s};
    int status;
    Bytes body;
    bool found = prepare(&a, &r, NULL) && http_send(&a, &r, &status, &body, NULL) && status == 200;
    arena_release(&a);
    return found;
}

char *http_get(Arena *a, const char *url, const HttpHeader *headers, size_t count, u32 timeout_s,
               Err *err) {
    HttpRequest r = {.method = "GET",
                     .text = url,
                     .headers = headers,
                     .header_count = count,
                     .timeout_s = timeout_s};
    int status;
    Bytes body;
    if (!prepare(a, &r, err) || !http_send(a, &r, &status, &body, err)) return NULL;
    if (!is_success(status)) {
        fail(err, "HTTP %d for %s", status, url);
        return NULL;
    }
    return checked_text(body, err);
}

char *http_post_json(Arena *a, const char *url, const char *body, const HttpHeader *headers,
                     size_t count, u32 timeout_s, Err *err) {
    HttpHeader *all = NEW_ARRAY(a, HttpHeader, count + 1);
    all[0] = (HttpHeader){"Content-Type", "application/json"};
    for (size_t i = 0; i < count; i++)
        all[i + 1] = headers[i];
    HttpRequest r = {.method = "POST",
                     .text = url,
                     .headers = all,
                     .header_count = count + 1,
                     .body = body,
                     .timeout_s = timeout_s};
    int status;
    Bytes reply;
    if (!prepare(a, &r, err) || !http_send(a, &r, &status, &reply, err)) return NULL;
    if (!is_success(status)) {
        fail(err, "HTTP %d: %s", status, str_trim(a, utf8_clean(a, reply.ptr, reply.len)));
        return NULL;
    }
    return checked_text(reply, err);
}

static bool make_parent(Arena *a, const char *file, Err *err) {
    const char *folder = path_folder(a, file);
    return !*folder || make_dirs(folder, err);
}

bool http_download(const char *url, const char *dest, u32 timeout_s, ChunkFn on_chunk, void *ctx,
                   Err *err) {
    Arena a = {0};
    HttpRequest r = {.method = "GET", .text = url, .timeout_s = timeout_s};
    bool ready = prepare(&a, &r, err) && make_parent(&a, dest, err);
    bool ok = ready && http_save(&r, dest, on_chunk, ctx, err);
    if (ready && !ok) remove_file(dest); // half a file must not pass for a whole one
    arena_release(&a);
    return ok;
}
