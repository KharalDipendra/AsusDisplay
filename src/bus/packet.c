#include "packet.h"
#include <string.h>

// The first payload byte of each message, as the standard numbers them.
enum {
    GET_VCP = 0x01,
    GET_VCP_REPLY = 0x02,
    SET_VCP = 0x03,
    GET_CAPS_REPLY = 0xE3,
    GET_CAPS = 0xF3,
};
enum { HOST_ADDRESS = 0x51, LENGTH_FLAG = 0x80, MONITOR_WRITE_ADDRESS = DDC_ADDRESS << 1 };
// A checksum covers the I2C address as well: the monitor's in a request, and in a reply this one,
// which stands for the host.
enum { VIRTUAL_HOST_ADDRESS = 0x50 };

static u8 checksum(u8 address, const u8 *bytes, size_t len) {
    u8 sum = address;
    for (size_t i = 0; i < len; i++)
        sum ^= bytes[i];
    return sum;
}

// ---- requests

// At most 5 bytes of payload fit.
static Packet frame(const u8 *payload, size_t len) {
    Packet p = {.len = (u8)(len + 3), .buf = {HOST_ADDRESS, (u8)(LENGTH_FLAG | len)}};
    memcpy(p.buf + 2, payload, len);
    p.buf[len + 2] = checksum(MONITOR_WRITE_ADDRESS, p.buf, len + 2);
    return p;
}
Packet packet_get_vcp(u8 code) {
    return frame((u8[]){GET_VCP, code}, 2);
}
Packet packet_set_vcp(u8 code, u16 value) {
    return frame((u8[]){SET_VCP, code, (u8)(value >> 8), (u8)value}, 4);
}
Packet packet_get_caps(u16 offset) {
    return frame((u8[]){GET_CAPS, (u8)(offset >> 8), (u8)offset}, 3);
}

// ---- replies

// The payload of a reply whose frame and checksum are right, or NULL.
static const u8 *unframe(const u8 *reply, size_t len, size_t *payload_len) {
    if (len < 3 || reply[0] != MONITOR_WRITE_ADDRESS || !(reply[1] & LENGTH_FLAG)) return NULL;
    size_t n = reply[1] & ~LENGTH_FLAG;
    if (!n || len < n + 3) return NULL;
    if (checksum(VIRTUAL_HOST_ADDRESS, reply, n + 2) != reply[n + 2]) return NULL;
    *payload_len = n;
    return reply + 2;
}

static u16 big_endian(const u8 *bytes) {
    return (u16)(bytes[0] << 8 | bytes[1]);
}

// Payload: kind, result, code, type, maximum (2 bytes), current value (2 bytes).
Reply reply_vcp(const u8 *reply, size_t len, u8 code, Vcp *out) {
    enum { RESULT_OK = 0x00, RESULT_UNSUPPORTED = 0x01, PAYLOAD_LEN = 8 };
    size_t n;
    const u8 *p = unframe(reply, len, &n);
    if (!p || n < 3 || p[0] != GET_VCP_REPLY || p[2] != code) return REPLY_RETRY;
    if (p[1] == RESULT_UNSUPPORTED) return REPLY_UNSUPPORTED;
    if (p[1] != RESULT_OK || n != PAYLOAD_LEN) return REPLY_RETRY;
    *out = (Vcp){.max = big_endian(p + 4), .current = big_endian(p + 6)};
    return REPLY_OK;
}

// Payload: kind, offset (2 bytes), text.
Reply reply_caps(const u8 *reply, size_t len, u16 offset, const u8 **data, size_t *data_len) {
    size_t n;
    const u8 *p = unframe(reply, len, &n);
    if (!p || n < 3 || p[0] != GET_CAPS_REPLY || big_endian(p + 1) != offset) return REPLY_RETRY;
    *data = p + 3;
    *data_len = n - 3;
    return REPLY_OK;
}
