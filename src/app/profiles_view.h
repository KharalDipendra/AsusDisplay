// The saved profiles. The service keeps the files; this is the list it last told.
#pragma once
#include "notice.h"
#include "service/channel.h"

typedef struct {
    Profiles list;
    // The one that was deleted last, for "Undo".
    Profile deleted;
    Arena arena, deleted_arena;
} ProfilesView;

void profiles_take(ProfilesView *v, Event *e);
void profiles_release(ProfilesView *v);

// Of what `monitor` shows now.
Notice profiles_save_as(MonitorHandle monitor, const char *name);
// `keep`: "Revert" goes back to it from now on (tray).
void profiles_apply(MonitorHandle monitor, const char *name, bool keep);
Notice profiles_delete(ProfilesView *v, const char *name);
Notice profiles_restore(const ProfilesView *v);
void profiles_export(const char *name, const char *path, bool for_displaywidget);
void profiles_import(const char *path);
