#include "output.h"
#include "base/console.h"
#include "base/number.h"
#include "base/text.h"
#include "base/utf8.h"

void print_json(Arena *a, const Json *json) {
    out_fmt("%s\n", json_text(a, json, true));
}

void print_one_or_all(Arena *a, const Json *list) {
    print_json(a, list->count == 1 ? list->child : list);
}

void print_result(Arena *a, const Command *c, const Json *json, const char *text) {
    if (c->json)
        print_json(a, json);
    else if (text)
        out_fmt("%s\n", text);
}

void print_padded(const char *text, int width) {
    out_puts(text);
    for (int n = (int)utf8_len(text); n < width; n++)
        out_puts(" ");
}

Json *object_with(Arena *a, const char *key, Json *value) {
    Json *o = json_object(a);
    json_set(o, key, value);
    return o;
}

Json *about_monitor(Arena *a, const Monitor *m) {
    Json *o = object_with(a, "model", json_new_str(a, m->model.name));
    json_set(o, "id", json_new_str(a, m->id));
    return o;
}

Json *code_json(Arena *a, u8 code) {
    return json_new_str(a, str_fmt(a, "0x%02X", code));
}

const char *on_off(bool on) {
    return on ? "on" : "off";
}

bool parse_on_off(const char *word, bool *on, Err *err) {
    if (parse_bool(word, on)) return true;
    *on = str_is(word, "enable") || str_is(word, "enabled");
    if (*on || str_is(word, "disable") || str_is(word, "disabled")) return true;
    return fail(err, "expected on/off, got '%s'", word);
}
