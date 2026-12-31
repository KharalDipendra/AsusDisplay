#include "answer.h"
#include "output.h"
#include "base/console.h"
#include "base/text.h"

// ---- as text

static void print_monitor(const MonitorRow *m) {
    out_fmt("%zu: ", m->index);
    print_padded(m->model, 12);
    out_puts(" ");
    print_padded(m->id, 14);
    out_puts(" ");
    print_padded(m->connector ? m->connector : "", 6);
    out_fmt(" serial %s\n", m->serial ? m->serial : "-");
}

static void print_status(const StatusRow *status) {
    out_fmt("%s (%s, %s)\n", status->model, status->id, status->line);
    const char *shown = "";
    for (size_t i = 0; i < status->count; i++) {
        const SettingRow *s = &status->settings[i];
        if (!str_empty(s->group) && !str_eq(s->group, shown)) {
            out_fmt("\n  %s\n", s->group);
            shown = s->group;
        }
        out_puts("    ");
        print_padded(s->key ? s->key : "", 24);
        if (s->error)
            out_fmt(" <%s>\n", s->error);
        else
            out_fmt(" %s\n", s->text);
    }
}

// What a change did is not said.
static void print_answer_row(const Answer *answer, size_t row) {
    switch (answer->kind) {
    case QUERY_MONITORS: print_monitor(&answer->monitors[row]); break;
    case QUERY_STATUS: print_status(&answer->statuses[row]); break;
    case QUERY_GET: out_fmt("%s\n", answer->settings[row].text); break;
    case QUERY_SET: break;
    case QUERY_APPLY_PROFILE: out_fmt("%s\n", answer->applied[row].text); break;
    }
}

static void print_name(const char *model, const char *id) {
    out_fmt("== %s (%s)\n", model, id);
}

static void print_name_of_row(const Answer *answer, size_t row) {
    switch (answer->kind) {
    case QUERY_MONITORS: break;
    case QUERY_STATUS: print_name(answer->statuses[row].model, answer->statuses[row].id); break;
    case QUERY_GET:
    case QUERY_SET: print_name(answer->settings[row].model, answer->settings[row].id); break;
    case QUERY_APPLY_PROFILE:
        print_name(answer->applied[row].model, answer->applied[row].id);
        break;
    }
}

void print_answer(const Answer *answer) {
    for (size_t i = 0; i < answer->count; i++) {
        if (answer->count > 1) print_name_of_row(answer, i);
        print_answer_row(answer, i);
    }
}

// ---- as JSON

static void put_str(Arena *a, Json *o, const char *key, const char *value) {
    json_set(o, key, json_new_str(a, value));
}
static void put_bool(Arena *a, Json *o, const char *key, bool value) {
    json_set(o, key, json_new_bool(a, value));
}

static Json *monitor_json(Arena *a, const MonitorRow *m) {
    Json *o = object_with(a, "index", json_new_int(a, (i64)m->index));
    put_str(a, o, "model", m->model);
    put_str(a, o, "id", m->id);
    put_str(a, o, "connector", m->connector);
    put_str(a, o, "manufacturer", m->manufacturer);
    put_str(a, o, "serial", m->serial);
    put_str(a, o, "product_line", m->line);
    put_bool(a, o, "is_asus", m->is_asus);
    put_bool(a, o, "is_oled", m->is_oled);
    return o;
}

static Json *reading_json(Arena *a, const SettingRow *s) {
    Json *o = object_with(a, "key", json_new_str(a, s->key));
    put_str(a, o, "label", s->label);
    put_str(a, o, "code", s->code);
    json_set(o, "current", json_new_int(a, s->current));
    json_set(o, "max", json_new_int(a, s->max));
    put_str(a, o, "text", s->text);
    put_bool(a, o, "unavailable", s->is_locked);
    json_set(o, "on", s->is_switch ? json_new_bool(a, s->is_on) : json_null(a));
    put_str(a, o, "selected", s->selected);
    return o;
}

static Json *failure_json(Arena *a, const SettingRow *s) {
    Json *o = object_with(a, "key", json_new_str(a, s->key));
    put_str(a, o, "label", s->label);
    put_str(a, o, "group", s->group);
    put_str(a, o, "code", s->code);
    put_str(a, o, "error", s->error);
    return o;
}

static Json *status_json(Arena *a, const StatusRow *status) {
    Json *o = object_with(a, "model", json_new_str(a, status->model)), *settings = json_array(a);
    put_str(a, o, "id", status->id);
    put_str(a, o, "connector", status->connector);
    put_str(a, o, "product_line", status->line);
    put_bool(a, o, "is_oled", status->is_oled);
    json_set(o, "features", settings);
    for (size_t i = 0; i < status->count; i++) {
        const SettingRow *s = &status->settings[i];
        Json *setting = s->error ? failure_json(a, s) : reading_json(a, s);
        if (!s->error) put_str(a, setting, "group", s->group);
        json_add(settings, setting);
    }
    return o;
}

static Json *get_json(Arena *a, const SettingRow *s) {
    Json *o = reading_json(a, s);
    put_str(a, o, "model", s->model);
    put_str(a, o, "id", s->id);
    return o;
}

static Json *set_json(Arena *a, const SettingRow *s) {
    Json *o = object_with(a, "ok", json_new_bool(a, true));
    put_str(a, o, "model", s->model);
    put_str(a, o, "id", s->id);
    put_str(a, o, "key", s->key);
    put_str(a, o, "value", s->text);
    return o;
}

static Json *applied_json(Arena *a, const AppliedRow *applied) {
    Json *o = object_with(a, "model", json_new_str(a, applied->model));
    put_str(a, o, "id", applied->id);
    put_str(a, o, "profile", applied->profile);
    bool is_known = applied->written >= 0;
    json_set(o, "applied", is_known ? json_new_int(a, applied->written) : json_null(a));
    return o;
}

Json *answer_row_json(Arena *a, const Answer *answer, size_t row) {
    switch (answer->kind) {
    case QUERY_MONITORS: return monitor_json(a, &answer->monitors[row]);
    case QUERY_STATUS: return status_json(a, &answer->statuses[row]);
    case QUERY_GET: return get_json(a, &answer->settings[row]);
    case QUERY_SET: return set_json(a, &answer->settings[row]);
    case QUERY_APPLY_PROFILE: return applied_json(a, &answer->applied[row]);
    }
    return json_null(a);
}

Json *all_rows_json(Arena *a, const Answer *answer) {
    Json *rows = json_array(a);
    for (size_t i = 0; i < answer->count; i++)
        json_add(rows, answer_row_json(a, answer, i));
    return rows;
}
