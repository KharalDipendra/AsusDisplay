#include "cff.h"
#include "sfnt.h"

// ---- INDEX

// It begins with the number of items and the size of an offset. Then come the offsets, one more
// than there are items, and the items themselves.
enum { INDEX_HEADER_SIZE = 3 };

static u32 read_offset(const Font *f, u64 at, u32 size) {
    u32 value = 0;
    while (size--)
        value = value << 8 | read_u8(f, at++);
    return value;
}

u32 cff_index_count(const Font *f, u32 index) {
    return index ? read_u16(f, index) : 0;
}

FontTable cff_index_item(const Font *f, u32 index, u32 item) {
    u32 count = cff_index_count(f, index), size = read_u8(f, index + 2);
    if (item >= count || size < 1 || size > 4) return (FontTable){0};
    u64 offsets = (u64)index + INDEX_HEADER_SIZE + (u64)item * size;
    u32 start = read_offset(f, offsets, size), end = read_offset(f, offsets + size, size);
    // Offsets count from the byte before the data.
    u64 data = (u64)index + INDEX_HEADER_SIZE + (u64)(count + 1) * size - 1;
    if (end <= start || data + end > f->data.len) return (FontTable){0};
    return (FontTable){(u32)(data + start), end - start};
}

static u32 index_end(const Font *f, u32 index) {
    u32 count = read_u16(f, index), size = read_u8(f, index + 2);
    if (!count) return index + 2;
    u64 last_offset = (u64)index + INDEX_HEADER_SIZE + (u64)count * size;
    return index + 2 + (count + 1) * size + read_offset(f, last_offset, size);
}

// ---- DICT

int cff_integer(const Font *f, u32 first, u64 *at) {
    if (first == CFF_SHORT_INTEGER) {
        *at += 2;
        return read_i16(f, *at - 2);
    }
    if (first <= 246) return (int)first - 139;
    int second = (int)read_u8(f, (*at)++);
    if (first <= 250) return ((int)first - 247) * 256 + second + 108;
    return -((int)first - 251) * 256 - second - 108;
}

enum { LONG_INTEGER = 29, REAL_NUMBER = 30, NUMBER_ESCAPE = 255 };

// Moves `at` past an operand whose first byte was `first`. Fractions count as 0: nothing here needs
// one.
static int read_operand(const Font *f, u32 first, u64 *at, u64 end) {
    switch (first) {
    case LONG_INTEGER: *at += 4; return (int)read_u32(f, *at - 4);
    case REAL_NUMBER: {
        const u32 end_nibble = 15; // digits are half a byte each
        while (*at < end && (read_u8(f, (*at)++) & 15) != end_nibble) {
        }
        return 0;
    }
    case NUMBER_ESCAPE: return 0; // reserved
    default: return cff_integer(f, first, at);
    }
}

// Operators. Those of two bytes begin with OPERATOR_ESCAPE.
enum { LAST_OPERATOR = 21, OPERATOR_ESCAPE = 12 };
enum {
    DICT_CHAR_STRINGS = 17,
    DICT_PRIVATE = 18,
    DICT_SUBRS = 19,
    DICT_FD_ARRAY = OPERATOR_ESCAPE << 8 | 36,
    DICT_FD_SELECT = OPERATOR_ESCAPE << 8 | 37
};

// A DICT is a list of operands, each group followed by what they mean. Finds one operator and gives
// its first operands. Returns how many it has.
static int find_in_dict(const Font *f, FontTable dict, u32 wanted, int *values, int room) {
    int operands[48], count = 0;
    u64 at = dict.offset, end = dict.offset + (u64)dict.length;
    while (at < end) {
        u32 first = read_u8(f, at++);
        if (first > LAST_OPERATOR) {
            int value = read_operand(f, first, &at, end);
            if (count < (int)COUNT(operands)) operands[count++] = value;
            continue;
        }
        u32 operator= first == OPERATOR_ESCAPE ? first << 8 | read_u8(f, at++) : first;
        if (operator== wanted) {
            for (int i = 0; i < MIN(count, room); i++)
                values[i] = operands[i];
            return count;
        }
        count = 0;
    }
    return 0;
}

// An offset from the start of the table. 0: there is none.
static u32 find_offset(const Font *f, FontTable dict, u32 operator) {
    int value;
    if (!find_in_dict(f, dict, operator, & value, 1) || value <= 0) return 0;
    return f->cff.table.offset + (u32)value;
}

// ---- the font

// The subroutines that belong to the font, or the part of it, that this DICT describes.
static u32 local_subrs(const Font *f, FontTable dict) {
    int size_and_offset[2], subrs;
    if (find_in_dict(f, dict, DICT_PRIVATE, size_and_offset, 2) < 2) return 0;
    if (size_and_offset[0] <= 0 || size_and_offset[1] <= 0) return 0;
    u32 size = (u32)size_and_offset[0];
    u64 start = (u64)f->cff.table.offset + (u32)size_and_offset[1];
    if (start + size > f->data.len) return 0;
    FontTable private_dict = {(u32)start, size};
    if (!find_in_dict(f, private_dict, DICT_SUBRS, &subrs, 1) || subrs <= 0) return 0;
    return (u32)start + (u32)subrs;
}

bool cff_open(Font *f) {
    u32 start = f->cff.table.offset;
    if (read_u8(f, start) != 1) return false; // the major version
    u32 names = start + read_u8(f, start + 2);
    u32 top_dicts = index_end(f, names), strings = index_end(f, top_dicts);
    FontTable top_dict = cff_index_item(f, top_dicts, 0);
    f->cff.char_strings = find_offset(f, top_dict, DICT_CHAR_STRINGS);
    f->cff.global_subrs = index_end(f, strings);
    f->cff.local_subrs = local_subrs(f, top_dict);
    f->cff.fd_array = find_offset(f, top_dict, DICT_FD_ARRAY);
    f->cff.fd_select = find_offset(f, top_dict, DICT_FD_SELECT);
    return f->cff.char_strings != 0;
}

// Which part of a CID-keyed font a glyph belongs to, from its table FDSelect.
static u32 select_part(const Font *f, u32 glyph) {
    u32 table = f->cff.fd_select;
    if (!table) return 0;
    if (read_u8(f, table) == 0) return read_u8(f, table + 1 + glyph);
    // Ranges of glyphs. The last one that starts at or before this glyph has it.
    u32 ranges = table + 3, low = 0, high = read_u16(f, table + 1);
    while (low + 1 < high) {
        u32 middle = (low + high) / 2;
        if (read_u16(f, ranges + 3 * middle) <= glyph)
            low = middle;
        else
            high = middle;
    }
    return read_u8(f, ranges + 3 * low + 2);
}

// CID-keyed fonts, the usual kind for Chinese, Japanese and Korean, are made of parts with
// subroutines of their own.
u32 cff_glyph_subrs(const Font *f, u32 glyph) {
    if (!f->cff.fd_array) return f->cff.local_subrs;
    return local_subrs(f, cff_index_item(f, f->cff.fd_array, select_part(f, glyph)));
}
