// JSON tree: parse, build and print. Printing matches serde_json byte for byte, so files stay
// interchangeable with 1.2.x.
#pragma once
#include "base.h"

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
    u32 count; // elements of an array or object
    union {
        bool b;
        i64 i;
        double d;
        const char *s;
    };
    const char *key;    // name inside an object
    Json *child, *last; // first and last element
    Json *next;         // next sibling
};

// Parses a whole document. NULL on any syntax error or on nesting deeper than 127.
Json *json_parse(Arena *a, const char *text, Err *err);

// Reading. All of them accept NULL, so lookups chain: json_str(json_get(j, "name"), "").
Json *json_get(const Json *object, const char *key);
const char *json_str(const Json *j, const char *fallback);
i64 json_int(const Json *j, i64 fallback);
double json_double(const Json *j, double fallback);
bool json_bool(const Json *j, bool fallback);
static inline bool json_is(const Json *j, JsonKind kind) {
    return j && j->kind == kind;
}
#define JSON_EACH(item, parent) \
    for (Json *item = (parent) ? (parent)->child : NULL; item; item = item->next)

// Building.
Json *json_null(Arena *a);
Json *json_new_bool(Arena *a, bool b);
Json *json_new_int(Arena *a, i64 i);
Json *json_new_double(Arena *a, double d);
Json *json_new_str(Arena *a, const char *s); // NULL becomes null
Json *json_array(Arena *a);
Json *json_object(Arena *a);
void json_add(Json *array, Json *item);
void json_set(Json *object, const char *key, Json *value); // replaces an existing key in place
void json_sort(Json *object);                              // by key bytes, like a BTreeMap
Json *json_copy(Arena *a, const Json *j);

// Printing.
void json_write(Buf *b, const Json *j, bool pretty);
char *json_text(Arena *a, const Json *j, bool pretty);
void json_write_string(Buf *b, const char *s);
void json_write_double(Buf *b, double d);
