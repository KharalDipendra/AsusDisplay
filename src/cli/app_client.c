// Hands a command to the running app and prints what it answers.
#include "base/console.h"
#include "base/fields.h"
#include "base/text.h"
#include "commands.h"
#include "remote/connection.h"
#include <string.h>

static Json *request_for(Arena *a, const Args *args) {
    static const char *const names[] = {
        [CMD_LIST] = "list",
        [CMD_STATUS] = "status",
        [CMD_GET] = "get",
        [CMD_SET] = "set",
        [CMD_PROFILE_APPLY] = "apply_profile",
    };
    if ((size_t)args->command >= COUNT(names) || !names[args->command]) return NULL;
    Json *o = json_object(a);
    json_set(o, "cmd", json_new_str(a, names[args->command]));
    if (args->command == CMD_LIST) return o;
    json_set(o, "display", json_new_str(a, args->display));
    if (args->command == CMD_STATUS) json_set(o, "all", json_new_bool(a, args->all));
    if (args->command == CMD_PROFILE_APPLY) json_set(o, "name", json_new_str(a, args->text[0]));
    if (args->command == CMD_GET || args->command == CMD_SET)
        json_set(o, "feature", json_new_str(a, args->text[0]));
    if (args->command == CMD_SET) {
        json_set(o, "value", json_new_str(a, args->text[1]));
        json_set(o, "force", json_new_bool(a, args->force));
    }
    return o;
}

// ---- reading the answer

// The answer is copied name by name: what may be missing gets its default, unknown names are
// dropped, and one value of the wrong kind makes the whole answer unusable.
typedef struct {
    Arena *a;
    Fields from;
    Json *to;
} Copy;

static void copy_str(Copy *c, const char *key, bool may_be_missing) {
    bool missing = may_be_missing && !json_get(c->from.object, key);
    json_set(c->to, key, json_new_str(c->a, missing ? "" : field_str(&c->from, key)));
}
static void copy_bool(Copy *c, const char *key) {
    json_set(c->to, key, json_new_bool(c->a, field_bool_or(&c->from, key, false)));
}

// These are left out when they are missing or null.
static void copy_optional_str(Copy *c, const char *key) {
    const char *value = field_optional_str(&c->from, key);
    if (value) json_set(c->to, key, json_new_str(c->a, value));
}
static void copy_optional_u16(Copy *c, const char *key) {
    i32 value = field_optional_u16(&c->from, key);
    if (value >= 0) json_set(c->to, key, json_new_int(c->a, value));
}
static void copy_optional_bool(Copy *c, const char *key) {
    const Json *value = json_get(c->from.object, key);
    if (value && value->kind != JSON_NULL)
        json_set(c->to, key, json_new_bool(c->a, field_bool(&c->from, key)));
}

// A value of one setting. NULL when it is not understood; likewise below.
static Json *copy_item(Arena *a, const Json *from) {
    Copy c = {a, fields_of(from), json_object(a)};
    copy_str(&c, "model", true);
    copy_str(&c, "id", true);
    copy_str(&c, "text", true);
    copy_optional_str(&c, "key");
    copy_optional_str(&c, "label");
    copy_optional_str(&c, "group");
    copy_optional_str(&c, "code");
    copy_optional_u16(&c, "current");
    copy_optional_u16(&c, "max");
    copy_optional_bool(&c, "unavailable");
    copy_optional_bool(&c, "on");
    copy_optional_str(&c, "selected");
    copy_optional_str(&c, "error");
    return c.from.ok ? c.to : NULL;
}

static Json *copy_monitor(Arena *a, const Json *from) {
    Copy c = {a, fields_of(from), json_object(a)};
    json_set(c.to, "index", json_new_int(a, field_int(&c.from, "index", 0, INT64_MAX)));
    copy_str(&c, "model", false);
    copy_str(&c, "id", false);
    copy_optional_str(&c, "connector");
    copy_optional_str(&c, "manufacturer");
    copy_optional_str(&c, "serial");
    copy_str(&c, "product_line", true);
    copy_bool(&c, "is_asus");
    copy_bool(&c, "is_oled");
    return c.from.ok ? c.to : NULL;
}

static Json *copy_status(Arena *a, const Json *from) {
    Copy c = {a, fields_of(from), json_object(a)};
    Json *features = json_array(a);
    copy_str(&c, "model", false);
    copy_str(&c, "id", false);
    copy_optional_str(&c, "connector");
    json_set(c.to, "features", features);
    JSON_EACH (item, field_list_or_none(&c.from, "features")) {
        Json *copied = copy_item(a, item);
        if (!copied) return NULL;
        json_add(features, copied);
    }
    return c.from.ok ? c.to : NULL;
}

typedef Json *CopyEntry(Arena *a, const Json *from);

static Json *copy_list(Arena *a, Fields *reply, const char *key, CopyEntry *copy_entry) {
    Json *list = json_array(a);
    JSON_EACH (entry, field_list_or_none(reply, key)) {
        Json *copied = copy_entry(a, entry);
        if (!copied) {
            reply->ok = false;
            return list;
        }
        json_add(list, copied);
    }
    return list;
}

// The list the command asked for. All parts are looked at, because one wrong part makes the rest
// doubtful too.
static Json *copy_answer(Arena *a, const Json *reply, CommandId command) {
    Fields f = fields_of(reply);
    Json *items = copy_list(a, &f, "items", copy_item);
    Json *monitors = copy_list(a, &f, "monitors", copy_monitor);
    Json *statuses = copy_list(a, &f, "statuses", copy_status);
    field_optional_str(&f, "error");
    if (!f.ok) return NULL;
    return command == CMD_LIST ? monitors : command == CMD_STATUS ? statuses : items;
}

// ---- printing it

static const char *text_of(const Json *o, const char *key) {
    return json_str(json_get(o, key), "");
}

static void print_header(const Json *list, const Json *entry) {
    if (list->count > 1) out_fmt("== %s (%s)\n", text_of(entry, "model"), text_of(entry, "id"));
}

static void print_monitors(const Json *list) {
    JSON_EACH (m, list) {
        const char *connector = json_str(json_get(m, "connector"), NULL),
                   *serial = json_str(json_get(m, "serial"), NULL);
        print_monitor_row(json_int(json_get(m, "index"), 0), text_of(m, "model"), text_of(m, "id"),
                          connector, serial);
    }
}

static void print_statuses(const Json *list) {
    JSON_EACH (monitor, list) {
        print_header(list, monitor);
        out_fmt("%s (%s)\n", text_of(monitor, "model"), text_of(monitor, "id"));
        const char *shown = "";
        JSON_EACH (item, json_get(monitor, "features")) {
            const char *group = text_of(item, "group"),
                       *error = json_str(json_get(item, "error"), NULL);
            if (*group && !str_eq(group, shown)) out_fmt("\n  %s\n", shown = group);
            out_puts("    ");
            print_padded(text_of(item, "key"), 24);
            if (error)
                out_fmt(" <%s>\n", error);
            else
                out_fmt(" %s\n", text_of(item, "text"));
        }
    }
}

static void print_items(const Json *list) {
    JSON_EACH (item, list) {
        print_header(list, item);
        out_fmt("%s\n", text_of(item, "text"));
    }
}

static void print_changed(Arena *a, const Args *args, const Json *list) {
    if (!args->json) return;
    if (list->count) {
        print_one_or_all(a, list);
        return;
    }
    Json *o = json_object(a);
    json_set(o, "ok", json_new_bool(a, true));
    json_set(o, "feature", json_new_str(a, args->text[0]));
    json_set(o, "value", json_new_str(a, args->text[1]));
    print_json(a, o);
}

static void print_answer(Arena *a, const Args *args, const Json *list) {
    if (args->command == CMD_SET)
        print_changed(a, args, list);
    else if (args->json && args->command == CMD_LIST)
        print_json(a, list);
    else if (args->json)
        print_one_or_all(a, list);
    else if (args->command == CMD_LIST)
        print_monitors(list);
    else if (args->command == CMD_STATUS)
        print_statuses(list);
    else
        print_items(list);
}

AppAnswer run_in_app(Arena *a, const Args *args, Err *err) {
    enum { QUICK_MS = 8000, SLOW_MS = 20000 }; // slow: every setting is read, or many are written
    Json *request = request_for(a, args);
    if (!request) return APP_NOT_ASKED;
    bool slow = args->command == CMD_STATUS || args->command == CMD_PROFILE_APPLY;
    const Json *reply = ipc_request(a, request, slow ? SLOW_MS : QUICK_MS);
    const Json *list = reply ? copy_answer(a, reply, args->command) : NULL;
    if (!list) return APP_NOT_ASKED;
    if (json_bool(json_get(reply, "ok"), false)) {
        print_answer(a, args, list);
        return APP_DONE;
    }
    const char *reason = json_str(json_get(reply, "error"), "daemon request failed");
    if (strstr(reason, "unknown variant"))
        return APP_NOT_ASKED; // an older app that does not know this command
    fail(err, "%s", reason);
    return APP_FAILED;
}
