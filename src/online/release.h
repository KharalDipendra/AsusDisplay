// A release on GitHub: what its description says, and which of its files fits this installation.
#pragma once
#include "base/json.h"

// How this copy of the program came onto the computer, which decides how it can be replaced.
typedef enum {
    INSTALL_WINDOWS_SETUP,
    INSTALL_WINDOWS_PORTABLE,
    INSTALL_APPIMAGE,
    INSTALL_DEB,
    INSTALL_TARBALL,
    INSTALL_PACKAGE_MANAGER
} InstallKind;
const char *install_label(InstallKind kind); // "Windows Installer"
const char *install_id(InstallKind kind);    // "windows-installer"

typedef struct {
    // `latest` is without the "v" that the tag has.
    const char *current, *latest, *tag;
    bool available;
    const char *release_url, *notes;
    InstallKind kind;
    // The file for `kind`. NULL when the release has none.
    const char *asset_name, *asset_url;
    u64 asset_size;
    // The file with the checksums. NULL when the release has none.
    const char *sums_url;
} UpdateInfo;

// `json` is GitHub's description of the release.
bool update_parse(Arena *a, const char *json, const char *current, InstallKind kind,
                  UpdateInfo *out, Err *err);
UpdateInfo update_copy(Arena *a, const UpdateInfo *u);
Json *update_json(Arena *a, const UpdateInfo *u);

// Whether an address uses HTTPS and is on a host that GitHub keeps release files on.
bool release_url_allowed(const char *url);
// The SHA-256 of `file` in lower case, out of the text of a checksum file. NULL when it is not
// listed.
char *sums_find(Arena *a, const char *sums, const char *file);
