// See profiles.h.
#include "profiles.h"
#include "saved/profiles.h"

void profiles_publish(void) {
    Event e = {.kind = EVENT_PROFILES};
    e.profiles = profiles_list(&e.arena);
    event_send(e);
}

static void save_profile(const Desk *d, MonitorHandle handle, const char *name) {
    Monitor *m = desk_monitor(d, handle);
    if (!m) return;
    Arena t = {0};
    Snapshot values;
    Err err;
    monitor_new_round(m);
    bool ok = snapshot_take(m, FOR_PROFILE, &values, &err);
    if (ok) {
        Profile profile = profile_from(name, &m->model, &values);
        ok = profile_save(&t, &profile, &err);
    }
    if (ok) {
        profiles_publish();
        event_message(false, "Saved profile \"%s\"", name);
    } else {
        event_message(true, "Couldn't save profile: %s", err.msg);
    }
    arena_release(&t);
}

static void delete_profile(const char *name) {
    Err err;
    if (profile_delete(name, &err))
        profiles_publish();
    else
        event_message(true, "Couldn't delete profile: %s", err.msg);
}

// Undoes the deletion.
static void restore_profile(const Profile *profile) {
    Arena t = {0};
    Err err;
    if (profile_save(&t, profile, &err))
        profiles_publish();
    else
        event_message(true, "Couldn't restore profile: %s", err.msg);
    arena_release(&t);
}

// ASUS's program keeps other values for each product line. The name of the model tells the line;
// where it does not, the profile most likely is for the monitor on screen.
static ProductLine line_of(const Desk *d, const Profile *profile) {
    ProductLine line = profile->model ? model_from_name(profile->model).line : LINE_UNKNOWN;
    const Monitor *shown = desk_monitor(d, d->shown);
    return line == LINE_UNKNOWN && shown ? shown->model.line : line;
}

static void export_profile(const Desk *d, const Request *r) {
    const char *name = r->export_profile.name, *path = r->export_profile.path;
    Arena t = {0};
    Profile profile;
    Err err;
    bool ok = profile_load(&t, name, &profile, &err);
    if (ok && r->export_profile.for_displaywidget)
        ok = profile_export_displaywidget(&profile, line_of(d, &profile), path, &err);
    else if (ok)
        ok = profile_export(&profile, path, &err);
    if (ok)
        event_message(false, "Exported \"%s\" to %s", name, path);
    else
        event_message(true, "Export failed: %s", err.msg);
    arena_release(&t);
}

static void import_profile(const char *path) {
    Arena t = {0};
    Profile profile;
    Err err;
    if (profile_import(&t, path, &profile, &err)) {
        profiles_publish();
        event_message(false, "Imported profile \"%s\"", profile.name);
    } else {
        event_message(true, "Import failed: %s", err.msg);
    }
    arena_release(&t);
}

bool profiles_request(Desk *d, const Request *r) {
    switch (r->kind) {
    case REQUEST_SAVE_PROFILE: save_profile(d, r->monitor, r->profile.name); return true;
    case REQUEST_DELETE_PROFILE: delete_profile(r->profile.name); return true;
    case REQUEST_RESTORE_PROFILE: restore_profile(r->restore_profile); return true;
    case REQUEST_EXPORT_PROFILE: export_profile(d, r); return true;
    case REQUEST_IMPORT_PROFILE: import_profile(r->import_profile.path); return true;
    default: return false;
    }
}
