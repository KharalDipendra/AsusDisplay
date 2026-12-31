// Does what the command-line tool asks for, with the monitors the app has open already.
#include "../base/fields.h"
#include "worker.h"

static const char *const CLI_COMMANDS[] = {
    [CLI_LIST] = "list", [CLI_STATUS] = "status", [CLI_GET] = "get", [CLI_SET] = "set", [CLI_APPLY_PROFILE] = "apply_profile",
};

bool cli_request_parse(const Json *j, CliRequest *out, Err *err) {
    Fields f = fields_of(j);
    *out = (CliRequest){.kind = (CliKind)field_choice(&f, "cmd", CLI_COMMANDS, COUNT(CLI_COMMANDS))};
    if (!f.ok) return fail(err, "unknown command");
    if (out->kind == CLI_LIST) return true;
    out->display = field_optional_str(&f, "display");
    if (out->kind == CLI_STATUS) out->all = field_bool_or(&f, "all", false);
    if (out->kind == CLI_GET || out->kind == CLI_SET) out->feature = field_str(&f, "feature");
    if (out->kind == CLI_SET) {
        out->value = field_str(&f, "value");
        out->force = field_bool_or(&f, "force", false);
    }
    if (out->kind == CLI_APPLY_PROFILE) out->name = field_str(&f, "name");
    return f.ok || fail(err, "missing or wrong field");
}

// ---------------------------------------------------------------- answers

Json *cli_error(Arena *a, const char *text) {
    Json *reply = json_object(a);
    json_set(reply, "ok", json_new_bool(a, false));
    json_set(reply, "error", json_new_str(a, text));
    return reply;
}

static Json *answer(Arena *a, const char *name, Json *list) {
    Json *reply = json_object(a);
    json_set(reply, "ok", json_new_bool(a, true));
    if (list->count) json_set(reply, name, list);
    return reply;
}

static void set_text(Arena *a, Json *object, const char *key, const char *value) { json_set(object, key, json_new_str(a, value)); }
static void set_optional(Arena *a, Json *object, const char *key, const char *value) { if (value) set_text(a, object, key, value); }

static Json *new_item(Arena *a, const Monitor *m, const char *text) {
    Json *item = json_object(a);
    set_text(a, item, "model", m->model);
    set_text(a, item, "id", m->id);
    set_text(a, item, "text", text);
    return item;
}

static Json *feature_item(Arena *a, const Monitor *m, const Feature *f, const char *text, bool with_group) {
    Json *item = new_item(a, m, text);
    set_text(a, item, "key", f->key);
    set_text(a, item, "label", f->label);
    if (with_group) set_text(a, item, "group", f->group);
    set_text(a, item, "code", str_fmt(a, "0x%02X", f->code));
    return item;
}

static Json *reading_item(Arena *a, const Monitor *m, const Feature *f, const Reading *r) {
    Json *item = feature_item(a, m, f, r->text, true);
    json_set(item, "current", json_new_int(a, r->current));
    json_set(item, "max", json_new_int(a, r->max));
    json_set(item, "unavailable", json_new_bool(a, r->unavailable));
    if (r->is_toggle) json_set(item, "on", json_new_bool(a, r->on));
    set_optional(a, item, "selected", r->selected);
    return item;
}

// ---------------------------------------------------------------- commands

static Json *list_monitors(Worker *w, Arena *a) {
    Json *list = json_array(a);
    for (size_t i = 0; i < w->monitor_count; i++) {
        const Monitor *m = w->monitors[i].m;
        Json *item = json_object(a);
        json_set(item, "index", json_new_int(a, (i64)i));
        set_text(a, item, "model", m->model);
        set_text(a, item, "id", m->id);
        set_optional(a, item, "connector", m->connector);
        if (m->has_edid) set_text(a, item, "manufacturer", m->edid.manufacturer);
        if (m->has_edid && m->edid.has_serial) set_text(a, item, "serial", m->edid.serial);
        set_text(a, item, "product_line", product_line_name(m->line));
        json_set(item, "is_asus", json_new_bool(a, m->is_asus));
        json_set(item, "is_oled", json_new_bool(a, m->is_oled));
        json_add(list, item);
    }
    return answer(a, "monitors", list);
}

static Json *monitor_status(Monitor *m, Arena *a, bool all) {
    const Feature *defs[MAX_FEATURES];
    size_t count = monitor_features(m, all, defs);
    ReadCache cache = {.arena = a};
    Json *features = json_array(a);
    for (size_t i = 0; i < count; i++) {
        if (defs[i]->kind == KIND_ACTION) continue;
        Reading r;
        Err err;
        if (monitor_read(m, defs[i], &cache, &r, &err)) {
            json_add(features, reading_item(a, m, defs[i], &r));
        } else {
            Json *item = feature_item(a, m, defs[i], "", true);
            set_text(a, item, "error", err.msg);
            json_add(features, item);
        }
    }
    Json *status = json_object(a);
    set_text(a, status, "model", m->model);
    set_text(a, status, "id", m->id);
    set_optional(a, status, "connector", m->connector);
    json_set(status, "features", features);
    return status;
}

static Json *get_feature(Worker *w, Arena *a, size_t index, const CliRequest *r, Err *err) {
    Monitor *m = worker_monitor(w, index);
    const Feature *f = monitor_feature(m, r->feature);
    Reading value;
    if (!f) return fail(err, "unknown feature '%s', see 'features --all'", r->feature), NULL;
    return monitor_read(m, f, NULL, &value, err) ? reading_item(a, m, f, &value) : NULL;
}

static Json *set_feature(Worker *w, Arena *a, size_t index, const CliRequest *r, Err *err) {
    Monitor *m = worker_monitor(w, index);
    const Feature *f = monitor_feature(m, r->feature);
    if (!f) return fail(err, "unknown feature '%s', see 'features --all'", r->feature), NULL;
    if (!monitor_write(m, f, r->value, r->force, err)) return NULL;
    Json *item = feature_item(a, m, f, r->value, false);
    worker_after_cli_write(w, index, f->key, r->value);
    return item;
}

static Json *apply_profile(Worker *w, Arena *a, size_t index, const Profile *p, Err *err) {
    Monitor *m = worker_monitor(w, index);
    int written = profile_apply(m, p, err);
    if (written < 0) return NULL;
    Json *item = new_item(a, m, str_fmt(a, "applied profile '%s' (%d settings)", p->name, written));
    worker_load(w, index);
    worker_keep_all(w, index, false);
    return item;
}

static Json *run_on(Worker *w, Arena *a, size_t index, const CliRequest *r, const Profile *profile, Err *err) {
    switch (r->kind) {
    case CLI_STATUS: return monitor_status(worker_monitor(w, index), a, r->all);
    case CLI_GET: return get_feature(w, a, index, r, err);
    case CLI_SET: return set_feature(w, a, index, r, err);
    case CLI_APPLY_PROFILE: return apply_profile(w, a, index, profile, err);
    case CLI_LIST: break;
    }
    return NULL;
}

Json *worker_cli(Worker *w, Arena *a, const CliRequest *r) {
    if (r->kind == CLI_LIST) return list_monitors(w, a);
    Err err;
    Profile profile = {0};
    if (r->kind == CLI_APPLY_PROFILE && !profile_load(a, r->name, &profile, &err)) return cli_error(a, err.msg);
    size_t *picked, count;
    if (!monitors_select(a, w->found, w->monitor_count, r->display, &picked, &count, &err)) return cli_error(a, err.msg);
    Json *list = json_array(a);
    for (size_t i = 0; i < count; i++) {
        if (picked[i] >= w->monitor_count) continue;  // a write can lead to a new list of monitors
        Json *item = run_on(w, a, picked[i], r, &profile, &err);
        if (!item) return cli_error(a, err.msg);
        json_add(list, item);
    }
    return answer(a, r->kind == CLI_STATUS ? "statuses" : "items", list);
}
