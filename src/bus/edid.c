#include "edid.h"
#include "base/text.h"
#include "base/utf8.h"
#include <string.h>

// Where things stand in the block. The last quarter holds four descriptors, and those that begin
// with three zero bytes are texts or limits instead of a video timing.
enum {
    MANUFACTURER_AT = 8,
    DESCRIPTORS_AT = 54,
    DESCRIPTORS_END = 126,
    DESCRIPTOR_LEN = 18,
    DESCRIPTOR_TYPE_AT = 3,
    DESCRIPTOR_TEXT_AT = 5,
    DESCRIPTOR_TEXT_LEN = 13,
};
enum { TYPE_NAME = 0xFC, TYPE_SERIAL = 0xFF };

// Three letters of five bits each, A being 1.
static void manufacturer_letters(const u8 *data, char out[4]) {
    u16 packed = (u16)(data[MANUFACTURER_AT] << 8 | data[MANUFACTURER_AT + 1]);
    for (int i = 0; i < 3; i++)
        out[i] = (char)('@' + (packed >> (10 - 5 * i) & 0x1F));
    out[3] = 0;
}

// The text ends at a line break or NUL, without the spaces around it.
static void descriptor_text(const u8 *text, char out[40]) {
    size_t from = 0, to = 0;
    while (to < DESCRIPTOR_TEXT_LEN && text[to] != '\n' && text[to])
        to++;
    while (to > from && is_space(text[to - 1]))
        to--;
    while (from < to && is_space(text[from]))
        from++;
    char *o = out;
    // Bytes above 0x7F are not valid UTF-8 on their own; each becomes a replacement character.
    for (; from < to; from++) {
        if (text[from] < 0x80)
            *o++ = (char)text[from];
        else
            o += utf8_put(o, 0xFFFD);
    }
    *o = 0;
}

bool edid_parse(const u8 *data, size_t len, Edid *out) {
    static const u8 START[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    *out = (Edid){0};
    if (len < EDID_LEN || memcmp(data, START, sizeof START)) return false;
    manufacturer_letters(data, out->manufacturer);
    for (const u8 *d = data + DESCRIPTORS_AT; d < data + DESCRIPTORS_END; d += DESCRIPTOR_LEN) {
        if (d[0] || d[1] || d[2]) continue;
        if (d[DESCRIPTOR_TYPE_AT] == TYPE_NAME) {
            descriptor_text(d + DESCRIPTOR_TEXT_AT, out->name);
            out->has_name = true;
        }
        if (d[DESCRIPTOR_TYPE_AT] == TYPE_SERIAL) {
            descriptor_text(d + DESCRIPTOR_TEXT_AT, out->serial);
            out->has_serial = true;
        }
    }
    return true;
}
