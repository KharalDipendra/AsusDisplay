// JSON as a tree: reading it from text, building it and printing it. What is printed matches
// serde_json byte for byte, so files stay interchangeable with versions up to 1.2.x.
#pragma once
#include "arena.h"
#include "error.h"

typedef enum {
    JSON_NULL,
    JSON_BOOL,
    JSON_INT,
    JSON_DOUBLE,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} JsonKind;

typedef struct Json Json;
struct Json {
    JsonKind kind;
    // How many elements an array or object has.
    u32 count;
    union {
        bool b;
        i64 i;
        double d;
        const char *s;
    };
    // Its name, when it is in an object.
    const char *key;
    // The first and last element of an array or object.
    Json *child, *last;
    // The element after this one.
    Json *next;
};

// Takes a whole document. NULL on any mistake in it, and when it is nested deeper than 127.
Json *json_parse(Arena *a, const char *text, Err *err);
char *json_text(Arena *a, const Json *j, bool pretty);

// ---- reading. All of these accept NULL, so they can be chained:
// json_str(json_get(j, "name"), "")

Json *json_get(const Json *object, const char *key);
static inline bool json_is(const Json *j, JsonKind kind) {
    return j && j->kind == kind;
}
// The fallback is for a value of any other kind. json_double() takes whole numbers too.
bool json_bool(const Json *j, bool fallback);
i64 json_int(const Json *j, i64 fallback);
double json_double(const Json *j, double fallback);
const char *json_str(const Json *j, const char *fallback);
#define JSON_EACH(item, parent) \
    for (Json *item = (parent) ? (parent)->child : NULL; item; item = item->next)

// ---- building

Json *json_null(Arena *a);
Json *json_new_bool(Arena *a, bool b);
Json *json_new_int(Arena *a, i64 i);
Json *json_new_double(Arena *a, double d);
// Copies the string. NULL becomes null.
Json *json_new_str(Arena *a, const char *s);
Json *json_array(Arena *a);
Json *json_object(Arena *a);
// An element can be in one array or object only.
void json_add(Json *array, Json *item);
// Keeps the pointer to `key`. A value that is already there under this key is replaced in place.
void json_set(Json *object, const char *key, Json *value);
// By the bytes of the keys.
void json_sort(Json *object);
Json *json_copy(Arena *a, const Json *j);
