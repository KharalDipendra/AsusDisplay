// EDID: the 128 bytes in which a monitor says who made it and what it is called.
#pragma once
#include "base/types.h"

enum { EDID_LEN = 128 };

typedef struct {
    char manufacturer[4], name[40], serial[40];
    bool has_name, has_serial;
} Edid;

// False if the bytes are too few or do not start like an EDID. Longer data is fine: extension
// blocks follow the first one and are not looked at.
bool edid_parse(const u8 *data, size_t len, Edid *out);
