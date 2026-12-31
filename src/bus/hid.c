#include "hid.h"
#include "base/text.h"
#include <string.h>

bool hid_fits(const HidFilter *f, const HidAbilities *device) {
    if (device->output_len < f->min_output_len) return false;
    if (device->feature_len < f->min_feature_len) return false;
    for (int i = 0; i < f->usage_count; i++) {
        const HidUsage *wanted = &f->usages[i];
        if (wanted->page != device->page) continue;
        if (!wanted->usage || wanted->usage == device->usage) return true;
    }
    return !f->usage_count;
}

bool hid_read_exact(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err) {
    int n = hid_read(h, buf, len, timeout_ms, err);
    if (n <= 0) return false;
    return (size_t)n >= len || fail(err, "%s: short HID read (%d/%zu bytes)", h->path, n, len);
}

// ---- uevent

// A piece of a longer text.
typedef struct {
    const char *at;
    size_t len;
} Span;

static Span trimmed(const char *from, const char *to) {
    while (from < to && is_space((u8)*from))
        from++;
    while (to > from && is_space((u8)to[-1]))
        to--;
    return (Span){from, (size_t)(to - from)};
}

// Cuts off everything up to the next colon. The whole rest if there is none.
static Span next_field(Span *rest) {
    const char *colon = memchr(rest->at, ':', rest->len);
    Span field = {rest->at, colon ? (size_t)(colon - rest->at) : rest->len};
    size_t used = field.len + (colon ? 1 : 0);
    rest->at += used;
    rest->len -= used;
    return field;
}

static bool is_hex_of(Span digits, u32 wanted) {
    u32 value = 0;
    for (size_t i = 0; i < digits.len; i++) {
        int digit = hex_digit((u8)digits.at[i]);
        if (digit < 0 || value > UINT32_MAX >> 4) return false;
        value = value << 4 | (u32)digit;
    }
    return digits.len && value == wanted;
}

// "0003:00000B05:00001AC8": bus type, vendor, product.
static bool id_matches(Span id, u16 vid, u16 pid) {
    next_field(&id);
    Span vendor = next_field(&id), product = next_field(&id);
    return is_hex_of(vendor, vid) && is_hex_of(product, pid);
}

bool hid_parse_uevent(const char *text, u16 vid, u16 pid, char serial[128]) {
    bool matches = false, has_serial = false;
    *serial = 0;
    for (const char *line = text, *end; *line; line = *end ? end + 1 : end) {
        end = line + strcspn(line, "\n");
        const char *equals = memchr(line, '=', (size_t)(end - line));
        if (!equals) continue;
        Span value = trimmed(equals + 1, end);
        if (str_starts(line, "HID_ID=")) matches |= id_matches(value, vid, pid);
        if (str_starts(line, "HID_UNIQ=") && !has_serial) {
            has_serial = true;
            size_t len = MIN(value.len, (size_t)127);
            memcpy(serial, value.at, len);
            serial[len] = 0;
        }
    }
    return matches;
}
