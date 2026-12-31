// Saved profiles. Applying one is a query (ask.c).
#include "commands.h"
#include "output.h"
#include "base/console.h"
#include "base/text.h"
#include "saved/profiles.h"

static size_t setting_count(const Profile *p) {
    return codes_count(&p->values.has);
}

bool save_profile(Arena *a, Monitor *m, const Command *c, Json **result, Err *err) {
    Snapshot values;
    if (!snapshot_take(m, FOR_PROFILE, &values, err)) return false;
    Profile p = profile_from(c->profile_save.name, &m->model, &values);
    const char *path = profile_save(a, &p, err);
    if (!path) return false;
    if (!c->json)
        out_fmt("saved profile '%s' (%zu settings) to %s\n", p.name, setting_count(&p), path);
    *result = about_monitor(a, m);
    json_set(*result, "name", json_new_str(a, p.name));
    json_set(*result, "settings", json_new_int(a, (i64)setting_count(&p)));
    json_set(*result, "path", json_new_str(a, path));
    return true;
}

static void print_profile(const Profile *p) {
    print_padded(p->name, 24);
    out_puts(" ");
    print_padded(p->model, 14);
    out_fmt(" (%zu settings)\n", setting_count(p));
}

bool list_profiles(Arena *a, const Command *c, Err *err) {
    (void)err;
    Profiles profiles = profiles_list(a);
    Json *list = json_array(a);
    for (size_t i = 0; i < profiles.count; i++) {
        if (c->json)
            json_add(list, profile_json(a, &profiles.at[i]));
        else
            print_profile(&profiles.at[i]);
    }
    print_result(a, c, list, profiles.count ? NULL : "no saved profiles");
    return true;
}

bool delete_profile(Arena *a, const Command *c, Err *err) {
    const char *name = c->profile_delete.name;
    if (!profile_delete(name, err)) return false;
    print_result(a, c, object_with(a, "deleted", json_new_str(a, name)),
                 str_fmt(a, "deleted profile '%s'", name));
    return true;
}

bool export_profile(Arena *a, const Command *c, Err *err) {
    const char *file = c->profile_export.file;
    bool for_displaywidget = c->profile_export.for_displaywidget;
    Profile p;
    if (!profile_load(a, c->profile_export.name, &p, err)) return false;
    ProductLine line = model_from_name(p.model).line;
    bool ok = for_displaywidget ? profile_export_displaywidget(&p, line, file, err)
                                : profile_export(&p, file, err);
    if (!ok) return false;
    Json *o = object_with(a, "exported", json_new_str(a, p.name));
    json_set(o, "file", json_new_str(a, file));
    json_set(o, "dwc", json_new_bool(a, for_displaywidget));
    print_result(a, c, o, str_fmt(a, "exported profile '%s' to %s", p.name, file));
    return true;
}

bool import_profile(Arena *a, const Command *c, Err *err) {
    Profile p;
    if (!profile_import(a, c->profile_import.file, &p, err)) return false;
    print_result(a, c, profile_json(a, &p),
                 str_fmt(a, "imported profile '%s' (%zu settings)", p.name, setting_count(&p)));
    return true;
}
