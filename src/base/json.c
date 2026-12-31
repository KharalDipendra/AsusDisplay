// The tree itself. json_parse.c makes one from text and json_print.c the other way round.
#include "json.h"
#include "text.h"
#include <string.h>

// ---- reading

Json *json_get(const Json *object, const char *key) {
    if (!json_is(object, JSON_OBJECT)) return NULL;
    JSON_EACH (item, object)
        if (strcmp(item->key, key) == 0) return item;
    return NULL;
}

bool json_bool(const Json *j, bool fallback) {
    return json_is(j, JSON_BOOL) ? j->b : fallback;
}

i64 json_int(const Json *j, i64 fallback) {
    return json_is(j, JSON_INT) ? j->i : fallback;
}

double json_double(const Json *j, double fallback) {
    if (json_is(j, JSON_INT)) return (double)j->i;
    return json_is(j, JSON_DOUBLE) ? j->d : fallback;
}

const char *json_str(const Json *j, const char *fallback) {
    return json_is(j, JSON_STRING) ? j->s : fallback;
}

// ---- building

static Json *new_json(Arena *a, JsonKind kind) {
    Json *j = NEW(a, Json);
    j->kind = kind;
    return j;
}

Json *json_null(Arena *a) {
    return new_json(a, JSON_NULL);
}

Json *json_new_bool(Arena *a, bool b) {
    Json *j = new_json(a, JSON_BOOL);
    j->b = b;
    return j;
}

Json *json_new_int(Arena *a, i64 i) {
    Json *j = new_json(a, JSON_INT);
    j->i = i;
    return j;
}

Json *json_new_double(Arena *a, double d) {
    Json *j = new_json(a, JSON_DOUBLE);
    j->d = d;
    return j;
}

Json *json_new_str(Arena *a, const char *s) {
    if (!s) return json_null(a);
    Json *j = new_json(a, JSON_STRING);
    j->s = str_dup(a, s);
    return j;
}

Json *json_array(Arena *a) {
    return new_json(a, JSON_ARRAY);
}

Json *json_object(Arena *a) {
    return new_json(a, JSON_OBJECT);
}

void json_add(Json *array, Json *item) {
    item->next = NULL;
    if (array->last)
        array->last->next = item;
    else
        array->child = item;
    array->last = item;
    array->count++;
}

void json_set(Json *object, const char *key, Json *value) {
    value->key = key;
    Json *before = NULL, *old = object->child;
    while (old && strcmp(old->key, key) != 0) {
        before = old;
        old = old->next;
    }
    if (!old) {
        json_add(object, value);
        return;
    }
    value->next = old->next;
    if (before)
        before->next = value;
    else
        object->child = value;
    if (object->last == old) object->last = value;
}

void json_sort(Json *object) {
    Json *sorted = NULL, *next;
    for (Json *item = object->child; item; item = next) {
        next = item->next;
        Json **place = &sorted;
        while (*place && strcmp((*place)->key, item->key) < 0)
            place = &(*place)->next;
        item->next = *place;
        *place = item;
    }
    object->child = object->last = sorted;
    while (object->last && object->last->next)
        object->last = object->last->next;
}

Json *json_copy(Arena *a, const Json *j) {
    Json *copy = NEW(a, Json);
    *copy = *j;
    copy->key = str_dup(a, j->key);
    copy->child = copy->last = copy->next = NULL;
    copy->count = 0;
    if (j->kind == JSON_STRING) copy->s = str_dup(a, j->s);
    JSON_EACH (item, j)
        json_add(copy, json_copy(a, item));
    return copy;
}
