// DDC/CI messages as the VESA standard (DDC/CI v1.1) frames them. Linux sends them byte for byte;
// Windows does the framing itself. These functions touch no hardware.
#pragma once
#include "protocol.h"
#include "base/types.h"

// The monitor's address on the I2C bus.
enum { DDC_ADDRESS = 0x37 };

// ---- requests

// The bytes after the I2C address: who sends it, 0x80 | length, the payload and a checksum.
typedef struct {
    u8 len, buf[8];
} Packet;
Packet packet_get_vcp(u8 code);
Packet packet_set_vcp(u8 code, u16 value);
// Asks for the piece of the capabilities string that starts at `offset`.
Packet packet_get_caps(u16 offset);

// ---- replies

// How many bytes to read for each kind of reply.
enum { VCP_REPLY_LEN = 11, CAPS_REPLY_LEN = 38 };

typedef enum {
    REPLY_OK,
    // The monitor understood and does not have this code.
    REPLY_UNSUPPORTED,
    // Damaged, empty, or the answer to another request: ask again.
    REPLY_RETRY,
} Reply;
Reply reply_vcp(const u8 *reply, size_t len, u8 code, Vcp *out);
// `data` points into `reply`. A length of 0 is the end of the string.
Reply reply_caps(const u8 *reply, size_t len, u16 offset, const u8 **data, size_t *data_len);
