// What the commands need to print their results.
#pragma once
#include "command.h"

void print_json(Arena *a, const Json *json);
// A list with one element prints as that element.
void print_one_or_all(Arena *a, const Json *list);
// The result as JSON or as a line of text, whichever the user wants. `text` may be NULL.
void print_result(Arena *a, const Command *c, const Json *json, const char *text);
// Fills up to a number of characters, not bytes.
void print_padded(const char *text, int width);

// {"model": ..., "id": ...}, which is how most results about a monitor start.
Json *about_monitor(Arena *a, const Monitor *m);
Json *object_with(Arena *a, const char *key, Json *value);
// "0x10"
Json *code_json(Arena *a, u8 code);

const char *on_off(bool on);
bool parse_on_off(const char *word, bool *on, Err *err);
