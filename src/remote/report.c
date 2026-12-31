#include "report.h"
#include "base/buf.h"
#include "base/text.h"
#include "monitor/codes.h"
#include <string.h>

// ---- Markdown

// Text from the monitor may not break the table it is put into.
static void put_escaped(Buf *b, const char *s) {
    for (; *s; s++) {
        if (*s == '\r') continue;
        if (*s == '|' || *s == '`') buf_putc(b, '\\');
        buf_putc(b, *s == '\n' ? ' ' : *s);
    }
}

static void put_field(Buf *b, const char *field, const char *value) {
    buf_fmt(b, "| %s | ", field);
    put_escaped(b, value);
    buf_puts(b, " |\n");
}

// Longer than any run of three or four backticks inside the text.
static const char *code_fence(const char *body) {
    if (strstr(body, "````")) return "`````";
    return strstr(body, "```") ? "````" : "```";
}

// ---- sections

static char *firmware_text(Arena *a, Monitor *m) {
    Vcp v;
    if (monitor_look_at_code(m, VCP_FIRMWARE, &v, NULL))
        return str_fmt(a, "%u (panel 0x%02X)", v.max, v.current & 0xFF);
    if (monitor_look_at_code(m, VCP_CUSTOMIZED, &v, NULL))
        return str_fmt(a, "0xFA=%u (max %u)", v.current, v.max);
    return str_dup(a, "unavailable");
}

static const char *table_name(Layout layout) {
    switch (layout) {
    case LAYOUT_NEW: return "new (v2)";
    case LAYOUT_DISPLAYWIDGET: return "old DisplayWidget";
    case LAYOUT_LEGACY:
    case LAYOUT_UNKNOWN: break;
    }
    return "legacy";
}

static void put_identity(Buf *b, Monitor *m, const char *firmware, const Caps *caps) {
    Arena *a = b->arena;
    const char *table = table_name(monitor_layout(m));
    const char *line = product_line_name(m->model.line);
    const char *codes = caps ? str_fmt(a, "%zu", codes_count(&caps->codes)) : "unavailable";
    buf_puts(b, "## Monitor Identity\n\n| Field | Value |\n|---|---|\n");
    put_field(b, "Model", m->model.name);
    put_field(b, "Connector", m->connector ? m->connector : "-");
    buf_puts(b, "| Bus / ID | `");
    put_escaped(b, m->id);
    buf_puts(b, "` |\n");
    put_field(b, "Panel Type", str_fmt(a, "%s%s", line, m->model.is_oled ? " (OLED)" : ""));
    buf_fmt(b, "| ASUS Detected | %s (0xEF vendor: %s) |\n", m->is_asus ? "true" : "false",
            m->speaks_asus ? "true" : "false");
    put_field(b, "VCP Table", table);
    put_field(b, "Firmware", firmware);
    put_field(b, "Capabilities VCP Count", codes);
}

static void put_capabilities(Buf *b, const char *raw) {
    const char *fence = code_fence(raw);
    buf_fmt(b, "\n## Raw Capabilities\n\n%stext\n%s\n%s\n", fence, raw, fence);
}

static void put_setting(Buf *b, Monitor *m, const Setting *s) {
    Reading r;
    Err err;
    buf_fmt(b, "| `0x%02X` | ", s->code);
    put_escaped(b, s->label);
    buf_fmt(b, " | `%s` | ", setting_key(s->id));
    if (!monitor_read(m, s, &r, &err)) {
        buf_putc(b, '<');
        put_escaped(b, err.msg);
        buf_puts(b, "> | - | - |\n");
        return;
    }
    char text[READING_TEXT];
    reading_text(s, &r, text);
    Vcp shown = reading_numbers(s, &r);
    put_escaped(b, text);
    buf_fmt(b, " | %u | `0x%04X` (`0x%02X` / `0x%02X`) |\n", shown.max, shown.current,
            shown.current >> 8, shown.current & 0xFF);
}

static void put_settings(Buf *b, Monitor *m) {
    buf_puts(b, "\n## Supported Features\n\n"
                "| Code | Feature | CLI Name | Value | Max | Raw (SH/SL) |\n"
                "|---|---|---|---|---|---|\n");
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(m, id);
        if (s && s->kind != ACTION) put_setting(b, m, s);
    }
}

// Shows codes of ASUS that this program does not know yet.
static void put_vendor_scan(Buf *b, Monitor *m) {
    enum { FIRST = 0xE0, LAST = 0xFE };
    bool found = false;
    buf_puts(b, "\n## Vendor VCP Scan (`0xE0`–`0xFE`)\n\n"
                "| Code | Current | Max | Raw (SH/SL) |\n"
                "|---|---|---|---|\n");
    for (u32 code = FIRST; code <= LAST; code++) {
        Vcp v;
        if (!monitor_look_at_code(m, (u8)code, &v, NULL)) continue;
        found = true;
        buf_fmt(b, "| `0x%02X` | %u (`0x%04X`) | %u (`0x%04X`) | `0x%02X` / `0x%02X` |\n", code,
                v.current, v.current, v.max, v.max, v.current >> 8, v.current & 0xFF);
    }
    if (!found) buf_puts(b, "| - | No responding vendor VCP codes | - | - |\n");
}

char *device_report(Arena *a, Monitor *m) {
    Buf b = {.arena = a};
    Err err = {0};
    monitor_new_round(m);
    const char *firmware = firmware_text(a, m);
    const Caps *caps = monitor_caps(m, &err);
    put_identity(&b, m, firmware, caps);
    put_capabilities(&b, caps ? caps->raw : str_fmt(a, "<unavailable: %s>", err.msg));
    put_settings(&b, m);
    put_vendor_scan(&b, m);
    return buf_str(&b);
}
