#include "profiles_view.h"
#include "base/text.h"

void profiles_take(ProfilesView *v, Event *e) {
    v->list = e->profiles;
    arena_move(&v->arena, &e->arena);
}

void profiles_release(ProfilesView *v) {
    arena_release(&v->arena);
    arena_release(&v->deleted_arena);
}

// ---- saving and applying

Notice profiles_save_as(MonitorHandle monitor, const char *name) {
    if (is_blank(name)) return notice_error("Type a name for the profile first");
    Request r = {.kind = REQUEST_SAVE_PROFILE, .monitor = monitor};
    r.profile.name = str_trim(&r.arena, name);
    request_send(r);
    return (Notice){0};
}

void profiles_apply(MonitorHandle monitor, const char *name, bool keep) {
    Request r = {.kind = REQUEST_APPLY_PROFILE, .monitor = monitor};
    r.profile.name = str_dup(&r.arena, name);
    r.profile.keep = keep;
    request_send(r);
}

// ---- deleting

static const Profile *profile_named(const Profiles *profiles, const char *name) {
    for (size_t i = 0; i < profiles->count; i++)
        if (str_eqi(profiles->at[i].name, name)) return &profiles->at[i];
    return NULL;
}

Notice profiles_delete(ProfilesView *v, const char *name) {
    const Profile *p = profile_named(&v->list, name);
    Request r = {.kind = REQUEST_DELETE_PROFILE};
    r.profile.name = str_dup(&r.arena, name);
    request_send(r);
    if (!p) return notice_done("Deleted profile \"%s\"", name);
    arena_reset(&v->deleted_arena);
    v->deleted = profile_copy(&v->deleted_arena, p);
    return notice_with_undo(UNDO_DELETED_PROFILE, "Deleted profile \"%s\"", name);
}

Notice profiles_restore(const ProfilesView *v) {
    Request r = {.kind = REQUEST_RESTORE_PROFILE};
    r.restore_profile = NEW(&r.arena, Profile);
    *r.restore_profile = profile_copy(&r.arena, &v->deleted);
    request_send(r);
    return notice_done("Restored profile \"%s\"", v->deleted.name);
}

// ---- files

void profiles_export(const char *name, const char *path, bool for_displaywidget) {
    Request r = {.kind = REQUEST_EXPORT_PROFILE};
    r.export_profile.name = str_dup(&r.arena, name);
    r.export_profile.path = str_dup(&r.arena, path);
    r.export_profile.for_displaywidget = for_displaywidget;
    request_send(r);
}

void profiles_import(const char *path) {
    Request r = {.kind = REQUEST_IMPORT_PROFILE};
    r.import_profile.path = str_dup(&r.arena, path);
    request_send(r);
}
