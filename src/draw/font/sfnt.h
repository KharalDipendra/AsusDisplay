// Reading numbers and tables from a font file, whose container the specification calls "sfnt".
// Everything is big-endian. Outside of the file there are only zeros.
#pragma once
#include "font.h"
#include "base/types.h"

static inline u32 read_u8(const Font *f, u64 at) {
    return at < f->data.len ? f->data.ptr[at] : 0;
}

static inline int read_i8(const Font *f, u64 at) {
    return (int8_t)read_u8(f, at);
}

static inline u32 read_u16(const Font *f, u64 at) {
    if (at + 2 > f->data.len) return 0;
    const u8 *p = f->data.ptr + at;
    return (u32)p[0] << 8 | p[1];
}

static inline int read_i16(const Font *f, u64 at) {
    return (i16)read_u16(f, at);
}

static inline u32 read_u32(const Font *f, u64 at) {
    return read_u16(f, at) << 16 | read_u16(f, at + 2);
}

// A fraction from -2 to 2 with 14 binary places.
static inline float read_f2dot14(const Font *f, u64 at) {
    return (float)read_i16(f, at) / 16384;
}

// The name of a table as a number.
#define TAG(a, b, c, d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))

// `directory`: where the font's list of tables begins.
FontTable find_table(const Font *f, u32 directory, u32 tag);
