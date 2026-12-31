#include "fields.h"
#include "text.h"

Fields fields_of(const Json *j) {
    return (Fields){.object = j, .ok = json_is(j, JSON_OBJECT)};
}

// The value if it has the right kind. Otherwise the whole object is refused.
static const Json *require(Fields *f, const char *key, JsonKind kind) {
    const Json *value = json_get(f->object, key);
    if (json_is(value, kind)) return value;
    f->ok = false;
    return NULL;
}

// ---- must be there

bool field_bool(Fields *f, const char *key) {
    return json_bool(require(f, key, JSON_BOOL), false);
}

i64 field_int(Fields *f, const char *key, i64 min, i64 max) {
    i64 value = json_int(require(f, key, JSON_INT), min);
    if (value >= min && value <= max) return value;
    f->ok = false;
    return min;
}

const char *field_str(Fields *f, const char *key) {
    return json_str(require(f, key, JSON_STRING), "");
}

const Json *field_list(Fields *f, const char *key) {
    return require(f, key, JSON_ARRAY);
}

int field_choice(Fields *f, const char *key, const char *const *names, size_t count) {
    const char *name = field_str(f, key);
    for (size_t i = 0; i < count; i++)
        if (str_eq(name, names[i])) return (int)i;
    f->ok = false;
    return 0;
}

// ---- may be missing, but must be right when present

bool field_bool_or(Fields *f, const char *key, bool fallback) {
    return json_get(f->object, key) ? field_bool(f, key) : fallback;
}

i64 field_int_or(Fields *f, const char *key, i64 min, i64 max, i64 fallback) {
    return json_get(f->object, key) ? field_int(f, key, min, max) : fallback;
}

const Json *field_list_or_none(Fields *f, const char *key) {
    return json_get(f->object, key) ? field_list(f, key) : NULL;
}

// ---- may be missing or null

static bool is_unset(const Fields *f, const char *key) {
    const Json *value = json_get(f->object, key);
    return !value || value->kind == JSON_NULL;
}

const char *field_optional_str(Fields *f, const char *key) {
    return is_unset(f, key) ? NULL : field_str(f, key);
}

i32 field_optional_u16(Fields *f, const char *key) {
    return is_unset(f, key) ? -1 : (i32)field_int(f, key, 0, UINT16_MAX);
}

Json *json_optional_u16(Arena *a, i32 value) {
    return value < 0 ? json_null(a) : json_new_int(a, value);
}
