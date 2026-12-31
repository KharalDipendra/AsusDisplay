// What travels between the computer and the monitor: VCP values, DDC/CI packets and EDID.
#pragma once
#include "../base/base.h"

typedef struct { u16 current, max; } Vcp;  // reply to a "Get VCP Feature" request

// A set of VCP codes: one bit for each of the 256.
static inline bool codes_have(const u64 set[4], u8 code) { return set[code >> 6] >> (code & 63) & 1; }
static inline void codes_add(u64 set[4], u8 code) { set[code >> 6] |= 1ull << (code & 63); }
static inline void codes_drop(u64 set[4], u8 code) { set[code >> 6] &= ~(1ull << (code & 63)); }
static inline size_t codes_count(const u64 set[4]) {
    size_t n = 0;
    for (int i = 0; i < 4; i++) n += (size_t)__builtin_popcountll(set[i]);
    return n;
}

double sane_sleep_multiplier(double mult);         // 0.1 to 20, and 1.0 for anything that is not a positive number
void firmware_label(u16 version, char out[12]);    // MCE### up to 100, MCM### above

// ---------------------------------------------------------------- EDID

typedef struct { char manufacturer[4], name[40], serial[40]; bool has_name, has_serial; } Edid;
bool edid_parse(const u8 *data, size_t len, Edid *out);

// ---------------------------------------------------------------- DDC/CI framing (VESA DDC/CI v1.1)

enum { DDC_ADDRESS = 0x37, EDID_ADDRESS = 0x50, HOST_ADDRESS = 0x51, VCP_REPLY_LEN = 11, CAPS_REPLY_LEN = 38 };

typedef struct { u8 len, buf[8]; } Packet;
// Bytes after the I2C address: source, 0x80 | length, payload (5 bytes at most), XOR checksum.
Packet packet_make(const u8 *payload, size_t len);
Packet packet_get_vcp(u8 code);
Packet packet_set_vcp(u8 code, u16 value);
Packet packet_get_caps(u16 offset);

typedef enum { REPLY_OK, REPLY_UNSUPPORTED, REPLY_RETRY } Reply;
// Payload of a framed reply with a valid checksum, or NULL.
const u8 *reply_payload(const u8 *reply, size_t len, size_t *payload_len);
Reply reply_vcp(const u8 *reply, size_t len, u8 code, Vcp *out);
Reply reply_caps(const u8 *reply, size_t len, u16 offset, const u8 **data, size_t *data_len);
