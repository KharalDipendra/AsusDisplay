#include "commands.h"
#include "../platform/platform.h"

void print_json(Arena *a, const Json *j) { out_fmt("%s\n", json_text(a, j, true)); }

void print_one_or_all(Arena *a, const Json *list) { print_json(a, list->count == 1 ? list->child : list); }

void print_padded(const char *text, int width) {
    out_puts(text);
    for (int n = (int)utf8_len(text); n < width; n++) out_puts(" ");
}

void print_monitor_row(i64 index, const char *model, const char *id, const char *connector, const char *serial) {
    out_fmt("%lld: ", (long long)index);
    print_padded(model, 12);
    out_puts(" ");
    print_padded(id, 14);
    out_puts(" ");
    print_padded(connector ? connector : "", 6);
    out_fmt(" serial %s\n", serial ? serial : "-");
}

const char *on_off(bool on) { return on ? "on" : "off"; }

bool parse_on_off(const char *text, bool *on, Err *err) {
    if (parse_bool(text, on)) return true;
    Arena t = {0};
    const char *word = str_trim(&t, text);
    bool enable = str_eqi(word, "enable") || str_eqi(word, "enabled");
    bool disable = str_eqi(word, "disable") || str_eqi(word, "disabled");
    arena_release(&t);
    *on = enable;
    return enable || disable || fail(err, "expected on/off, got '%s'", text);
}
