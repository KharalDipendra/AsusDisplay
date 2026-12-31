// Strict reading of settings objects. One missing or wrong value refuses the whole object, so a damaged file is replaced by the
// defaults instead of being half understood. Versions up to 1.2.x read their files the same way.
//
//   Fields f = fields_of(json);
//   out.name = field_str(&f, "name");
//   return f.ok;
//
// Strings point into the JSON tree and live as long as its arena. Unknown names are ignored.
#pragma once
#include "json.h"

typedef struct { const Json *object; bool ok; } Fields;
Fields fields_of(const Json *j);                             // ok is false unless `j` is an object

// Required.
bool field_bool(Fields *f, const char *key);
i64 field_int(Fields *f, const char *key, i64 min, i64 max);
const char *field_str(Fields *f, const char *key);
int field_choice(Fields *f, const char *key, const char *const *names, size_t count);  // index of the name
const Json *field_list(Fields *f, const char *key);

// May be missing, but must be right when present.
bool field_bool_or(Fields *f, const char *key, bool fallback);
i64 field_int_or(Fields *f, const char *key, i64 min, i64 max, i64 fallback);
const Json *field_list_or_none(Fields *f, const char *key);  // NULL when missing

// May be missing or null.
const char *field_optional_str(Fields *f, const char *key);  // NULL when not set
i32 field_optional_u16(Fields *f, const char *key);          // -1 when not set
Json *json_optional_u16(Arena *a, i32 value);                // and back: null for -1
