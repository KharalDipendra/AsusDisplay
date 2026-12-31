#include "hid.h"

bool hid_caps_match(const HidFilter *f, u16 page, u16 usage, u16 output_len, u16 feature_len) {
    if (output_len < f->min_output_len || feature_len < f->min_feature_len) return false;
    for (int i = 0; i < f->usage_count; i++) {
        const HidUsage *u = &f->usages[i];
        if (u->page == page && (!u->usage || u->usage == usage)) return true;
    }
    return !f->usage_count;
}

// ---------------------------------------------------------------- uevent

// One hexadecimal field that ends at a colon or at the end of the line. Returns -1 for anything else.
static i64 hex_field(const char *s, size_t len) {
    i64 value = 0;
    if (!len) return -1;
    for (; len--; s++) {
        int c = to_lower((u8)*s);
        int digit = is_digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0 || value > UINT32_MAX >> 4) return -1;
        value = value << 4 | digit;
    }
    return value;
}

// "0003:00000B05:00001AC8": bus type, vendor, product.
static bool id_matches(const char *id, size_t len, u16 vid, u16 pid) {
    const char *vendor = memchr(id, ':', len), *end = id + len;
    if (!vendor++) return false;
    const char *product = memchr(vendor, ':', (size_t)(end - vendor));
    if (!product++) return false;
    const char *more = memchr(product, ':', (size_t)(end - product));
    if (more) end = more;
    return hex_field(vendor, (size_t)(product - 1 - vendor)) == vid && hex_field(product, (size_t)(end - product)) == pid;
}

bool hid_parse_uevent(const char *text, u16 vid, u16 pid, char serial[128]) {
    bool matches = false, has_serial = false;
    *serial = 0;
    for (const char *line = text; *line;) {
        size_t line_len = strcspn(line, "\n");
        const char *value = memchr(line, '=', line_len), *end = line + line_len;
        if (value++) {
            while (value < end && is_space((u8)*value)) value++;
            while (end > value && is_space((u8)end[-1])) end--;
            size_t len = (size_t)(end - value);
            if (str_starts(line, "HID_ID=")) matches |= id_matches(value, len, vid, pid);
            if (str_starts(line, "HID_UNIQ=") && !has_serial) {
                has_serial = true;
                len = MIN(len, (size_t)127);
                memcpy(serial, value, len);
                serial[len] = 0;
            }
        }
        line += line_len + (line[line_len] == '\n');
    }
    return matches;
}

// ---------------------------------------------------------------- reading

bool hid_read_exact(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err) {
    int n = hid_read(h, buf, len, timeout_ms, err);
    if (n <= 0) return false;
    return (size_t)n >= len || fail(err, "%s: short HID read (%d/%zu bytes)", h->path, n, len);
}
