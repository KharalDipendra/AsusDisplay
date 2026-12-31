// Checks GitHub for a newer release, verifies its SHA-256 and installs it the way this copy was
// installed.
#pragma once
#include "base/json.h"

typedef enum {
    INSTALL_WINDOWS_SETUP,
    INSTALL_WINDOWS_PORTABLE,
    INSTALL_APPIMAGE,
    INSTALL_DEB,
    INSTALL_TARBALL,
    INSTALL_PACKAGE_MANAGER
} InstallKind;
typedef struct {
    const char *current, *latest, *tag, *release_url, *notes;
    const char *asset_name, *asset_url, *sums_url; // NULL when the release has none
    u64 asset_size;
    InstallKind kind;
    bool available;
} UpdateInfo;
typedef struct {
    bool restarting;
    const char *message, *url;
} UpdateOutcome; // not restarting: the user has to do it from `url`

const char *install_label(InstallKind k);
const char *install_id(InstallKind k); // "windows-installer"
InstallKind install_kind(void);
int version_compare(const char *a, const char *b);
bool version_is_newer(const char *current, const char *latest);
bool release_url_allowed(const char *url);
bool update_parse(Arena *a, const char *json, const char *current, InstallKind kind,
                  UpdateInfo *out, Err *err);
bool update_check(Arena *a, UpdateInfo *out, Err *err);
Json *update_json(Arena *a, const UpdateInfo *u);
char *sums_find(Arena *a, const char *sums, const char *file); // hash in lower case, or NULL
bool update_apply(Arena *a, const UpdateInfo *u, bool relaunch_gui, bool interactive,
                  UpdateOutcome *out, Err *err);
