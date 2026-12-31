// What a monitor can do: its settings, those it lacks, its capabilities, and any code as it is.
#include "commands.h"
#include "output.h"
#include "base/console.h"
#include "base/number.h"
#include "base/str_list.h"
#include "base/text.h"

// ---- features, and debug

static Json *choices_json(Arena *a, const Setting *s) {
    Json *choices = json_array(a);
    for (size_t i = 0; i < s->choice_count; i++) {
        const Choice *choice = &s->choices[i];
        Json *o = object_with(a, "raw", json_new_int(a, setting_raw(s, choice->value)));
        json_set(o, "name", json_new_str(a, choice->name));
        json_set(o, "label", json_new_str(a, choice->label));
        json_add(choices, o);
    }
    return choices;
}

static Json *setting_json(Arena *a, const Setting *s) {
    Json *o = object_with(a, "key", json_new_str(a, setting_key(s->id)));
    json_set(o, "label", json_new_str(a, s->label));
    json_set(o, "code", json_new_int(a, s->code));
    json_set(o, "kind", json_new_str(a, kind_name(s->kind)));
    json_set(o, "group", json_new_str(a, group_name(setting_group(s->id))));
    json_set(o, "choices", choices_json(a, s));
    json_set(o, "force", json_new_bool(a, s->flags & ASKS_FIRST));
    json_set(o, "note", json_new_str(a, s->note));
    return o;
}

static void print_setting(Arena *a, const Setting *s) {
    const char *code = s->kind == SWITCH ? str_fmt(a, "0x%02X/%04X", s->code, s->mask)
                                         : str_fmt(a, "0x%02X", s->code);
    out_fmt("%-24s %-12s %s%s\n", setting_key(s->id), code, s->label,
            s->flags & ASKS_FIRST ? " (needs --force)" : "");
    if (!s->choice_count) return;
    StrList names = {.arena = a};
    for (size_t i = 0; i < s->choice_count; i++)
        list_push(&names, s->choices[i].name);
    out_fmt("%-37s %s\n", "", list_join(a, &names, ", "));
}

bool show_features(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    (void)err;
    Json *list = json_array(a);
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = c->features.all ? monitor_setting(m, id) : monitor_supported(m, id);
        if (!s) continue;
        json_add(list, setting_json(a, s));
        if (!c->json) print_setting(a, s);
    }
    *result = about_monitor(a, m);
    json_set(*result, "features", list);
    return true;
}

bool show_missing(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    (void)err;
    Json *list = json_array(a);
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_setting(m, id);
        Lack lack = s ? monitor_lack(m, s) : LACK_NOTHING;
        if (lack == LACK_NOTHING) continue;
        char reason[LACK_TEXT];
        lack_text(lack, s, reason);
        Json *o = setting_json(a, s);
        json_set(o, "reason", json_new_str(a, reason));
        json_add(list, o);
        if (!c->json) out_fmt("%-24s 0x%02X  %s\n", setting_key(id), s->code, reason);
    }
    if (!c->json && !list->count) out_puts("every known setting is supported on this monitor\n");
    *result = about_monitor(a, m);
    json_set(*result, "unsupported", list);
    return true;
}

// ---- caps

static Json *code_values_json(Arena *a, const Caps *caps, u8 code) {
    size_t count;
    const u16 *values = caps_values(caps, code, &count);
    Json *list = json_array(a);
    for (size_t i = 0; i < count; i++)
        json_add(list, json_new_str(a, str_fmt(a, "0x%02X", values[i])));
    return list;
}

static void print_code_values(const Caps *caps, u8 code) {
    size_t count;
    const u16 *values = caps_values(caps, code, &count);
    // The space behind the code is there without values too.
    out_fmt("0x%02X ", code);
    for (size_t i = 0; i < count; i++)
        out_fmt("%s%02X", i ? " " : "", values[i]);
    out_puts("\n");
}

bool show_capabilities(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    const Caps *caps = monitor_caps(m, err);
    if (!caps) return false;
    Json *codes = json_object(a);
    if (!c->json) out_fmt("%s\n\n", caps->raw);
    for (u32 code = 0; code <= UINT8_MAX; code++) {
        if (!caps_has(caps, (u8)code)) continue;
        if (c->json)
            json_set(codes, str_fmt(a, "0x%02X", code), code_values_json(a, caps, (u8)code));
        else
            print_code_values(caps, (u8)code);
    }
    *result = about_monitor(a, m);
    json_set(*result, "raw", json_new_str(a, caps->raw));
    json_set(*result, "vcp", codes);
    return true;
}

// ---- raw

static bool write_code(Arena *a, Monitor *m, u8 code, const char *text, Json **result, Err *err) {
    i64 value;
    if (!parse_number(text, &value) || value < 0 || value > UINT16_MAX)
        return fail(err, "value must be 0-65535");
    if (!monitor_write_code(m, code, (u16)value, NULL, err)) return false;
    *result = object_with(a, "ok", json_new_bool(a, true));
    json_set(*result, "model", json_new_str(a, m->model.name));
    json_set(*result, "id", json_new_str(a, m->id));
    json_set(*result, "code", code_json(a, code));
    json_set(*result, "value", json_new_int(a, value));
    return true;
}

bool read_or_write_code(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    i64 code;
    if (!parse_number(c->raw.code, &code) || code < 0 || code > UINT8_MAX)
        return fail(err, "code must be 0-255 (0xE2 or 226)");
    if (c->raw.value) return write_code(a, m, (u8)code, c->raw.value, result, err);

    Vcp is;
    if (!monitor_read_code(m, (u8)code, &is, err)) return false;
    *result = about_monitor(a, m);
    json_set(*result, "code", code_json(a, (u8)code));
    json_set(*result, "current", json_new_int(a, is.current));
    json_set(*result, "max", json_new_int(a, is.max));
    if (!c->json) {
        out_fmt("current %u (0x%04X), max %u (0x%04X)\n", is.current, is.current, is.max, is.max);
    }
    return true;
}
