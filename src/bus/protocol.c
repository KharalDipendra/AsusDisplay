#include "protocol.h"
#include "base/text.h"
#include "base/utf8.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

double sane_sleep_multiplier(double mult) {
    return isfinite(mult) && mult > 0 ? CLAMP(mult, 0.1, 20.0) : 1.0;
}
void firmware_label(u16 version, char out[12]) {
    snprintf(out, 12, "%s%03u", version <= 100 ? "MCE" : "MCM", version);
}

// ---- EDID

static void descriptor_text(const u8 *d, char out[40]) {
    size_t from = 0, to = 0;
    while (to < 13 && d[to] != '\n' && d[to])
        to++;
    while (to > from && is_space(d[to - 1]))
        to--;
    while (from < to && is_space(d[from]))
        from++;
    char *o = out;
    // Bytes above 0x7F are not valid UTF-8 on their own; show them the way a lossy decoder would.
    for (; from < to; from++) {
        if (d[from] < 0x80)
            *o++ = (char)d[from];
        else
            o += utf8_put(o, 0xFFFD);
    }
    *o = 0;
}

bool edid_parse(const u8 *data, size_t len, Edid *out) {
    static const u8 header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    *out = (Edid){0};
    if (len < 128 || memcmp(data, header, 8)) return false;
    u16 id = (u16)(data[8] << 8 | data[9]);
    for (int i = 0; i < 3; i++)
        out->manufacturer[i] = (char)('@' + (id >> (10 - 5 * i) & 0x1F));
    for (const u8 *d = data + 54; d < data + 126; d += 18) {
        if (d[0] || d[1] || d[2]) continue;
        if (d[3] == 0xFC) {
            descriptor_text(d + 5, out->name);
            out->has_name = true;
        }
        if (d[3] == 0xFF) {
            descriptor_text(d + 5, out->serial);
            out->has_serial = true;
        }
    }
    return true;
}

// ---- DDC/CI framing

// The first byte of each message, as the standard numbers them.
enum {
    GET_VCP = 0x01,
    GET_VCP_REPLY = 0x02,
    SET_VCP = 0x03,
    GET_CAPS = 0xF3,
    GET_CAPS_REPLY = 0xE3
};
enum { MAX_PAYLOAD = 5 };
// A checksum covers the I2C address as well: the monitor's in a request, and in a reply this one,
// which stands for the host.
enum { VIRTUAL_HOST_ADDRESS = 0x50 };

static u8 checksum(u8 seed, const u8 *p, size_t n) {
    while (n--)
        seed ^= *p++;
    return seed;
}

Packet packet_make(const u8 *payload, size_t len) {
    len = MIN(len, (size_t)MAX_PAYLOAD);
    Packet p = {.len = (u8)(len + 3), .buf = {HOST_ADDRESS, (u8)(0x80 | len)}};
    memcpy(p.buf + 2, payload, len);
    p.buf[len + 2] = checksum(DDC_ADDRESS << 1, p.buf, len + 2);
    return p;
}
Packet packet_get_vcp(u8 code) {
    return packet_make((u8[]){GET_VCP, code}, 2);
}
Packet packet_set_vcp(u8 code, u16 value) {
    return packet_make((u8[]){SET_VCP, code, (u8)(value >> 8), (u8)value}, 4);
}
Packet packet_get_caps(u16 offset) {
    return packet_make((u8[]){GET_CAPS, (u8)(offset >> 8), (u8)offset}, 3);
}

const u8 *reply_payload(const u8 *r, size_t len, size_t *payload_len) {
    if (len < 3 || r[0] != DDC_ADDRESS << 1 || !(r[1] & 0x80)) return NULL;
    size_t n = r[1] & 0x7F;
    if (!n || len < n + 3 || checksum(VIRTUAL_HOST_ADDRESS, r, n + 2) != r[n + 2]) return NULL;
    *payload_len = n;
    return r + 2;
}

Reply reply_vcp(const u8 *r, size_t len, u8 code, Vcp *out) {
    size_t n;
    const u8 *p = reply_payload(r, len, &n);
    if (!p || n < 3 || p[0] != GET_VCP_REPLY || p[2] != code) return REPLY_RETRY;
    if (p[1] == 0x01) return REPLY_UNSUPPORTED;
    if (p[1] != 0x00 || n != 8) return REPLY_RETRY;
    *out = (Vcp){.max = (u16)(p[4] << 8 | p[5]), .current = (u16)(p[6] << 8 | p[7])};
    return REPLY_OK;
}

Reply reply_caps(const u8 *r, size_t len, u16 offset, const u8 **data, size_t *data_len) {
    size_t n;
    const u8 *p = reply_payload(r, len, &n);
    if (!p || n < 3 || p[0] != GET_CAPS_REPLY || (p[1] << 8 | p[2]) != offset) return REPLY_RETRY;
    *data = p + 3;
    *data_len = n - 3;
    return REPLY_OK;
}
