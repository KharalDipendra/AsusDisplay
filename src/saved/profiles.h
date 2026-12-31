// Saved monitor settings: capture, apply, and exchange with ASUS DisplayWidget Center.
#pragma once
#include "base/json.h"
#include "monitor/monitor.h"

typedef struct {
    const char *key;
    i64 value;
} ProfileValue;
typedef struct {
    const char *name, *model;
    ProfileValue *values, *asus;
    size_t value_count, asus_count;
} Profile; // sorted by key
typedef struct {
    Profile *at;
    size_t count;
} Profiles;

char *profiles_dir(Arena *a);
char *profile_file_name(Arena *a, const char *name); // safe on every system, without ".json"
Profiles profiles_list(Arena *a);
bool profile_load(Arena *a, const char *name, Profile *out, Err *err);
bool profile_parse(Arena *a, const char *json, const char *fallback_name, Profile *out, Err *err);
Json *profile_json(Arena *a, const Profile *p);
char *profile_save(Arena *a, const Profile *p, Err *err); // the path, or NULL
bool profile_delete(const char *name, Err *err);
bool profile_export(const Profile *p, const char *path, Err *err);
bool profile_export_dwc(const Profile *p, ProductLine line, const char *path, Err *err);
bool profile_import(Arena *a, const char *path, Profile *out, Err *err);
bool profile_capture(Arena *a, Monitor *m, const char *name, Profile *out, Err *err);
int profile_apply(Monitor *m, const Profile *p, Err *err); // settings written, -1 on error
