#include "report.h"
#include "base/buf.h"
#include "base/error.h"
#include "base/text.h"
#include <stdio.h>
#include <string.h>

// Text from the monitor may not break the Markdown table it is put into.
static void put_escaped(Buf *b, const char *s) {
    for (; *s; s++) {
        if (*s == '\r') continue;
        if (*s == '|' || *s == '`') buf_putc(b, '\\');
        buf_putc(b, *s == '\n' ? ' ' : *s);
    }
}
static void put_row(Buf *b, const char *field, const char *value) {
    buf_fmt(b, "| %s | ", field);
    put_escaped(b, value);
    buf_puts(b, " |\n");
}
// One backtick longer than any run of three or four inside the text.
static const char *code_fence(const char *body) {
    return strstr(body, "````") ? "`````" : strstr(body, "```") ? "````" : "```";
}

// ---- sections

static char *firmware_text(Arena *a, Monitor *m, ReadCache *cache) {
    Vcp v;
    if (monitor_get_cached(m, VCP_FIRMWARE, cache, &v, NULL))
        return str_fmt(a, "%u (panel 0x%02X)", v.max, v.current & 0xFF);
    if (monitor_get_cached(m, VCP_CUSTOMIZED, cache, &v, NULL))
        return str_fmt(a, "0xFA=%u (max %u)", v.current, v.max);
    return str_dup(a, "unavailable");
}

static void put_identity(Buf *b, Monitor *m, const char *firmware, const Caps *caps) {
    Arena *a = b->arena;
    const char *table = monitor_old_layout(m)  ? "old DisplayWidget"
                        : monitor_new_table(m) ? "new (v2)"
                                               : "legacy";
    buf_puts(b, "## Monitor Identity\n\n| Field | Value |\n|---|---|\n");
    put_row(b, "Model", m->model);
    put_row(b, "Connector", m->connector ? m->connector : "-");
    buf_puts(b, "| Bus / ID | `");
    put_escaped(b, m->id);
    buf_puts(b, "` |\n");
    put_row(b, "Panel Type",
            str_fmt(a, "%s%s", product_line_name(m->line), m->is_oled ? " (OLED)" : ""));
    buf_fmt(b, "| ASUS Detected | %s (0xEF vendor: %s) |\n", m->is_asus ? "true" : "false",
            monitor_speaks_asus(m) ? "true" : "false");
    put_row(b, "VCP Table", table);
    put_row(b, "Firmware", firmware);
    put_row(b, "Capabilities VCP Count",
            caps ? str_fmt(a, "%zu", caps_count(caps)) : "unavailable");
}

static void put_capabilities(Buf *b, const char *raw) {
    const char *fence = code_fence(raw);
    buf_fmt(b, "\n## Raw Capabilities\n\n%stext\n%s\n%s\n", fence, raw, fence);
}

static void put_features(Buf *b, Monitor *m, ReadCache *cache) {
    const Feature *features[MAX_FEATURES];
    size_t count = monitor_features(m, false, features);
    buf_puts(
        b,
        "\n## Supported Features\n\n| Code | Feature | CLI Name | Value | Max | Raw (SH/SL) |\n|---|---|---|---|---|---|\n");
    for (size_t i = 0; i < count; i++) {
        const Feature *f = features[i];
        if (f->kind == KIND_ACTION) continue;
        Reading r;
        Err err = {0};
        buf_fmt(b, "| `0x%02X` | ", f->code);
        put_escaped(b, f->label);
        buf_fmt(b, " | `%s` | ", f->key);
        if (monitor_read(m, f, cache, &r, &err)) {
            put_escaped(b, r.text);
            buf_fmt(b, " | %u | `0x%04X` (`0x%02X` / `0x%02X`) |\n", r.max, r.current,
                    r.current >> 8, r.current & 0xFF);
        } else {
            buf_putc(b, '<');
            put_escaped(b, err.msg);
            buf_puts(b, "> | - | - |\n");
        }
    }
}

static void put_vendor_scan(Buf *b, Monitor *m, ReadCache *cache) {
    bool found = false;
    buf_puts(
        b,
        "\n## Vendor VCP Scan (`0xE0`–`0xFE`)\n\n| Code | Current | Max | Raw (SH/SL) |\n|---|---|---|---|\n");
    for (u32 code = 0xE0; code <= 0xFE; code++) {
        Vcp v;
        if (!monitor_get_cached(m, (u8)code, cache, &v, NULL)) continue;
        found = true;
        buf_fmt(b, "| `0x%02X` | %u (`0x%04X`) | %u (`0x%04X`) | `0x%02X` / `0x%02X` |\n", code,
                v.current, v.current, v.max, v.max, v.current >> 8, v.current & 0xFF);
    }
    if (!found) buf_puts(b, "| - | No responding vendor VCP codes | - | - |\n");
}

char *device_report(Arena *a, Monitor *m) {
    Buf b = {.arena = a};
    ReadCache cache = {.arena = a};
    Err err = {0};
    char *firmware = firmware_text(a, m, &cache);
    const Caps *caps = monitor_caps(m, &err);
    put_identity(&b, m, firmware, caps);
    put_capabilities(&b, caps ? caps->raw : str_fmt(a, "<unavailable: %s>", err.msg));
    put_features(&b, m, &cache);
    put_vendor_scan(&b, m, &cache);
    return buf_str(&b);
}
