// Strict reading of settings objects. One missing or wrong value refuses the whole object, so a
// damaged file is replaced by the defaults instead of being half understood. Versions up to 1.2.x
// read their files the same way.
//
//   Fields f = fields_of(json);
//   out.name = field_str(&f, "name");
//   return f.ok;
//
// Strings point into the JSON tree and live as long as its arena. Unknown names are ignored.
#pragma once
#include "json.h"

typedef struct {
    const Json *object;
    bool ok;
} Fields;

// `ok` is false from the start unless `j` is an object.
Fields fields_of(const Json *j);

// ---- must be there

bool field_bool(Fields *f, const char *key);
i64 field_int(Fields *f, const char *key, i64 min, i64 max);
const char *field_str(Fields *f, const char *key);
const Json *field_list(Fields *f, const char *key);
// One of a few words. Returns its index in `names`.
int field_choice(Fields *f, const char *key, const char *const *names, size_t count);

// ---- may be missing, but must be right when present

bool field_bool_or(Fields *f, const char *key, bool fallback);
i64 field_int_or(Fields *f, const char *key, i64 min, i64 max, i64 fallback);
// NULL when missing.
const Json *field_list_or_none(Fields *f, const char *key);

// ---- may be missing or null

// NULL when not set.
const char *field_optional_str(Fields *f, const char *key);
// A number of 16 bits, or -1 when not set; and the way back, with null for -1.
i32 field_optional_u16(Fields *f, const char *key);
Json *json_optional_u16(Arena *a, i32 value);
