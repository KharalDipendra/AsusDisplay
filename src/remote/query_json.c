// A query and its answer as one line of JSON each, in the format of version 1.2.x: tool and app may
// be of different versions.
//
//   {"cmd":"set","display":null,"feature":"brightness","value":"40","force":false}
//   {"ok":true,"items":[{"model":"PG27AQDM","id":"/dev/i2c-5","text":"40", ...}]}
//   {"ok":false,"error":"no monitor 7, see 'list'"}
//
// In a query what is not set is null. In an answer it is left out, and so is an empty list. New
// members are only ever added, and may be missing in what comes from another version.
#include "query.h"
#include "base/fields.h"
#include "monitor/model.h"
#include <string.h>

static void put_str(Arena *a, Json *object, const char *key, const char *value) {
    json_set(object, key, json_new_str(a, value));
}
static void put_str_if_any(Arena *a, Json *object, const char *key, const char *value) {
    if (value) put_str(a, object, key, value);
}
static void put_bool(Arena *a, Json *object, const char *key, bool value) {
    json_set(object, key, json_new_bool(a, value));
}
static void put_int(Arena *a, Json *object, const char *key, i64 value) {
    json_set(object, key, json_new_int(a, value));
}

// ---- the query

static const char *const COMMANDS[] = {
    [QUERY_MONITORS] = "list",
    [QUERY_STATUS] = "status",
    [QUERY_GET] = "get",
    [QUERY_SET] = "set",
    [QUERY_APPLY_PROFILE] = "apply_profile",
};

Json *query_json(Arena *a, const Query *query) {
    Json *json = json_object(a);
    put_str(a, json, "cmd", COMMANDS[query->kind]);
    if (query->kind != QUERY_MONITORS) put_str(a, json, "display", query->display);
    switch (query->kind) {
    case QUERY_MONITORS: break;
    case QUERY_STATUS: put_bool(a, json, "all", query->status.all); break;
    case QUERY_GET: put_str(a, json, "feature", query->get.key); break;
    case QUERY_SET:
        put_str(a, json, "feature", query->set.key);
        put_str(a, json, "value", query->set.value);
        put_bool(a, json, "force", query->set.force);
        break;
    case QUERY_APPLY_PROFILE: put_str(a, json, "name", query->apply_profile.name); break;
    }
    return json;
}

bool query_from_json(const Json *json, Query *out, Err *err) {
    Fields f = fields_of(json);
    *out = (Query){.kind = (QueryKind)field_choice(&f, "cmd", COMMANDS, COUNT(COMMANDS))};
    if (!f.ok) return fail(err, "unknown command");
    if (out->kind != QUERY_MONITORS) out->display = field_optional_str(&f, "display");
    switch (out->kind) {
    case QUERY_MONITORS: break;
    case QUERY_STATUS: out->status.all = field_bool_or(&f, "all", false); break;
    case QUERY_GET: out->get.key = field_str(&f, "feature"); break;
    case QUERY_SET:
        out->set.key = field_str(&f, "feature");
        out->set.value = field_str(&f, "value");
        out->set.force = field_bool_or(&f, "force", false);
        break;
    case QUERY_APPLY_PROFILE: out->apply_profile.name = field_str(&f, "name"); break;
    }
    return f.ok || fail(err, "missing or wrong field");
}

// ---- writing an answer

static Json *monitor_json(Arena *a, const MonitorRow *m) {
    Json *json = json_object(a);
    put_int(a, json, "index", (i64)m->index);
    put_str(a, json, "model", m->model);
    put_str(a, json, "id", m->id);
    put_str_if_any(a, json, "connector", m->connector);
    put_str_if_any(a, json, "manufacturer", m->manufacturer);
    put_str_if_any(a, json, "serial", m->serial);
    put_str(a, json, "product_line", m->line);
    put_bool(a, json, "is_asus", m->is_asus);
    put_bool(a, json, "is_oled", m->is_oled);
    return json;
}

// How the rows of all queries for one monitor start.
static Json *item_json(Arena *a, const char *model, const char *id, const char *text) {
    Json *json = json_object(a);
    put_str(a, json, "model", model);
    put_str(a, json, "id", id);
    put_str(a, json, "text", text ? text : "");
    return json;
}

static Json *setting_json(Arena *a, const SettingRow *s) {
    Json *json = item_json(a, s->model, s->id, s->text);
    put_str_if_any(a, json, "key", s->key);
    put_str_if_any(a, json, "label", s->label);
    put_str_if_any(a, json, "group", s->group);
    put_str_if_any(a, json, "code", s->code);
    if (s->was_read) {
        put_int(a, json, "current", s->current);
        put_int(a, json, "max", s->max);
        put_bool(a, json, "unavailable", s->is_locked);
    }
    if (s->is_switch) put_bool(a, json, "on", s->is_on);
    put_str_if_any(a, json, "selected", s->selected);
    put_str_if_any(a, json, "error", s->error);
    return json;
}

static Json *status_json(Arena *a, const StatusRow *status) {
    Json *json = json_object(a), *settings = json_array(a);
    put_str(a, json, "model", status->model);
    put_str(a, json, "id", status->id);
    put_str_if_any(a, json, "connector", status->connector);
    for (size_t i = 0; i < status->count; i++)
        json_add(settings, setting_json(a, &status->settings[i]));
    json_set(json, "features", settings);
    return json;
}

static Json *applied_json(Arena *a, const AppliedRow *applied) {
    Json *json = item_json(a, applied->model, applied->id, applied->text);
    put_str_if_any(a, json, "profile", applied->profile);
    if (applied->written >= 0) put_int(a, json, "applied", applied->written);
    return json;
}

static Json *row_json(Arena *a, const Answer *answer, size_t row) {
    switch (answer->kind) {
    case QUERY_MONITORS: return monitor_json(a, &answer->monitors[row]);
    case QUERY_STATUS: return status_json(a, &answer->statuses[row]);
    case QUERY_GET:
    case QUERY_SET: return setting_json(a, &answer->settings[row]);
    case QUERY_APPLY_PROFILE: return applied_json(a, &answer->applied[row]);
    }
    return json_null(a);
}

static const char *list_name(QueryKind kind) {
    return kind == QUERY_MONITORS ? "monitors" : kind == QUERY_STATUS ? "statuses" : "items";
}

Json *answer_json(Arena *a, const Answer *answer) {
    Json *json = json_object(a);
    put_bool(a, json, "ok", true);
    if (!answer->count) return json;
    Json *rows = json_array(a);
    for (size_t i = 0; i < answer->count; i++)
        json_add(rows, row_json(a, answer, i));
    json_set(json, list_name(answer->kind), rows);
    return json;
}

Json *answer_error_json(Arena *a, const char *message) {
    Json *json = json_object(a);
    put_bool(a, json, "ok", false);
    put_str(a, json, "error", message);
    return json;
}

// ---- reading an answer. A missing text is an empty one

static const char *str_or_empty(Fields *f, const char *key) {
    return json_get(f->object, key) ? field_str(f, key) : "";
}

static MonitorRow monitor_from(const Json *json, bool *ok) {
    Fields f = fields_of(json);
    MonitorRow row = {
        .index = (size_t)field_int(&f, "index", 0, INT64_MAX),
        .model = field_str(&f, "model"),
        .id = field_str(&f, "id"),
        .connector = field_optional_str(&f, "connector"),
        .manufacturer = field_optional_str(&f, "manufacturer"),
        .serial = field_optional_str(&f, "serial"),
        .line = str_or_empty(&f, "product_line"),
        .is_asus = field_bool_or(&f, "is_asus", false),
        .is_oled = field_bool_or(&f, "is_oled", false),
    };
    *ok &= f.ok;
    return row;
}

static bool is_set(const Fields *f, const char *key) {
    const Json *value = json_get(f->object, key);
    return value && value->kind != JSON_NULL;
}

static SettingRow setting_from(const Json *json, bool *ok) {
    Fields f = fields_of(json);
    SettingRow row = {
        .model = str_or_empty(&f, "model"),
        .id = str_or_empty(&f, "id"),
        .text = str_or_empty(&f, "text"),
        .key = field_optional_str(&f, "key"),
        .label = field_optional_str(&f, "label"),
        .group = field_optional_str(&f, "group"),
        .code = field_optional_str(&f, "code"),
        .was_read = is_set(&f, "current"),
        .is_switch = is_set(&f, "on"),
        .selected = field_optional_str(&f, "selected"),
        .error = field_optional_str(&f, "error"),
    };
    row.current = (u16)MAX(field_optional_u16(&f, "current"), 0);
    row.max = (u16)MAX(field_optional_u16(&f, "max"), 0);
    row.is_locked = is_set(&f, "unavailable") && field_bool(&f, "unavailable");
    row.is_on = row.is_switch && field_bool(&f, "on");
    *ok &= f.ok;
    return row;
}

static StatusRow status_from(Arena *a, const Json *json, bool *ok) {
    Fields f = fields_of(json);
    StatusRow row = {
        .model = field_str(&f, "model"),
        .id = field_str(&f, "id"),
        .connector = field_optional_str(&f, "connector"),
    };
    const Json *settings = field_list_or_none(&f, "features");
    *ok &= f.ok;
    if (!f.ok) return row;
    // The app does not send these two, since they follow from the name.
    Model model = model_from_name(row.model);
    row.line = product_line_name(model.line);
    row.is_oled = model.is_oled;
    row.settings = NEW_ARRAY(a, SettingRow, settings ? settings->count : 0);
    JSON_EACH (item, settings)
        row.settings[row.count++] = setting_from(item, ok);
    return row;
}

static AppliedRow applied_from(const Json *json, bool *ok) {
    Fields f = fields_of(json);
    AppliedRow row = {
        .model = str_or_empty(&f, "model"),
        .id = str_or_empty(&f, "id"),
        .text = str_or_empty(&f, "text"),
        .profile = field_optional_str(&f, "profile"),
        .written = field_optional_u16(&f, "applied"),
    };
    *ok &= f.ok;
    return row;
}

static bool rows_from(Arena *a, const Json *list, Answer *out) {
    bool ok = true;
    size_t count = list ? list->count : 0, *n = &out->count;
    switch (out->kind) {
    case QUERY_MONITORS:
        out->monitors = NEW_ARRAY(a, MonitorRow, count);
        JSON_EACH (item, list)
            out->monitors[(*n)++] = monitor_from(item, &ok);
        break;
    case QUERY_STATUS:
        out->statuses = NEW_ARRAY(a, StatusRow, count);
        JSON_EACH (item, list)
            out->statuses[(*n)++] = status_from(a, item, &ok);
        break;
    case QUERY_GET:
    case QUERY_SET:
        out->settings = NEW_ARRAY(a, SettingRow, count);
        JSON_EACH (item, list)
            out->settings[(*n)++] = setting_from(item, &ok);
        break;
    case QUERY_APPLY_PROFILE:
        out->applied = NEW_ARRAY(a, AppliedRow, count);
        JSON_EACH (item, list)
            out->applied[(*n)++] = applied_from(item, &ok);
        break;
    }
    return ok;
}

ReplyKind answer_from_json(Arena *a, const Json *json, QueryKind asked, Answer *out, Err *err) {
    Fields f = fields_of(json);
    const char *reason = field_optional_str(&f, "error");
    bool has_answers = field_bool(&f, "ok");
    const Json *list = field_list_or_none(&f, list_name(asked));
    *out = (Answer){.kind = asked};
    if (f.ok && has_answers && rows_from(a, list, out)) return REPLY_ANSWERS;
    if (!f.ok || has_answers)
        fail(err, "the running app gave an answer that makes no sense");
    else
        fail(err, "%s", reason ? reason : "daemon request failed");
    // These are the words of an app too old for the question.
    bool is_old = f.ok && !has_answers && reason && strstr(reason, "unknown variant");
    return is_old ? REPLY_IS_FROM_OLD_APP : REPLY_REFUSES;
}
