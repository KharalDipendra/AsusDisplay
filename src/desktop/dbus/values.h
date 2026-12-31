// Values in the D-Bus format, in and out.
//
// A signature says which types follow one another: y byte, b boolean, i and u 32-bit numbers, t a
// 64-bit one, s text, o object path, g signature, a an array of what comes next, (...) a struct,
// {..} an entry of a dictionary, and v a value that brings its own signature. Every value starts at
// a multiple of its size, counted from the start of the message's body.
#pragma once
#include "base/types.h"
#include "../memory_linux.h"

// ---- out

typedef ByteQueue BusWriter;

void put_byte(BusWriter *w, u8 v);
void put_u32(BusWriter *w, u32 v);
static inline void put_i32(BusWriter *w, i32 v) {
    put_u32(w, (u32)v);
}
static inline void put_bool(BusWriter *w, bool v) {
    put_u32(w, v);
}
// Object paths as well.
void put_text(BusWriter *w, const char *s);
void put_signature(BusWriter *w, const char *s);
// The start of a struct or a dictionary entry; its members follow.
void put_struct(BusWriter *w);

// put_array(), the elements, put_array_end().
typedef struct {
    size_t length_at, first;
} BusArray;
// So that the first element starts where it has to: 8 for structs and dictionary entries, 4 for
// numbers and text, 1 for bytes and variants.
BusArray put_array(BusWriter *w, size_t element_align);
void put_array_end(BusWriter *w, BusArray a);

// `signature` is "s" or "o".
void put_variant_text(BusWriter *w, const char *signature, const char *s);
// "u", "i" or "b".
void put_variant_u32(BusWriter *w, const char *signature, u32 v);
// Entries of the usual dictionary, a{sv}.
void put_entry_text(BusWriter *w, const char *key, const char *value);
void put_entry_u32(BusWriter *w, const char *key, const char *signature, u32 v);

// ---- in
// Messages come from other programs, so every length is checked. When something is off the reader
// stops being `ok`, and from then on everything reads as 0, "" or false: check it once at the end.

typedef struct {
    // Places are counted from `start`; what is still to be read is between `at` and `end`.
    const u8 *start, *at, *end;
    // What is still to come.
    const char *signature;
    // The type of an array's elements, NULL when this doesn't read an array.
    const char *element, *element_end;
    bool ok;
} BusReader;

// Whether exactly this is still to come.
bool reader_is(const BusReader *r, const char *signature);
// Each fails unless the next value has that type.
u8 read_byte(BusReader *r);
// u, i or b.
u32 read_u32(BusReader *r);
u64 read_u64(BusReader *r);
// s, o or g.
const char *read_text_value(BusReader *r);
// Steps into a struct or a dictionary entry.
bool read_struct(BusReader *r);
// Steps over a value that is read through the result.
BusReader read_variant(BusReader *r);
BusReader read_array(BusReader *r);
// To an array's next element, whatever was left unread of the one before. False after the last.
bool read_item(BusReader *items);

// Whether it is a list of complete types. Readers rely on it.
bool signature_is_valid(const char *signature);
