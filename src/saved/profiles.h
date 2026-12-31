// Profiles: the settings of a monitor under a name, one file each. Taking and writing the values is
// up to monitor/snapshot.h.
#pragma once
#include "base/json.h"
#include "monitor/snapshot.h"

typedef struct {
    const char *name;
    // "ASUS" when an imported file does not say.
    const char *model;
    Snapshot values;
    // The basic ones of the same values, all of them after importing a file of ASUS's program. Only
    // kept for the file: nothing here uses them.
    Snapshot asus;
} Profile;
typedef struct {
    Profile *at;
    size_t count;
} Profiles;

// Keeps the strings of both.
Profile profile_from(const char *name, const Model *model, const Snapshot *values);
Profile profile_copy(Arena *a, const Profile *p);

// Sorted by name. Damaged files are left out.
Profiles profiles_list(Arena *a);
bool profile_load(Arena *a, const char *name, Profile *out, Err *err);
// Returns the path, or NULL.
char *profile_save(Arena *a, const Profile *p, Err *err);
bool profile_delete(const char *name, Err *err);

// ---- files of the user's choice

bool profile_export(const Profile *p, const char *path, Err *err);
// In the format of ASUS DisplayWidget Center.
bool profile_export_displaywidget(const Profile *p, ProductLine line, const char *path, Err *err);
// Reads both formats and saves the profile.
bool profile_import(Arena *a, const char *path, Profile *out, Err *err);

// ---- the text of a file

char *profiles_dir(Arena *a);
// Safe on every system, without ".json".
char *profile_file_name(Arena *a, const char *name);
bool profile_parse(Arena *a, const char *json, const char *fallback_name, Profile *out, Err *err);
Json *profile_json(Arena *a, const Profile *p);
