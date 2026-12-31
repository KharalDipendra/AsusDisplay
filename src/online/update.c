#include "update.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/sha256.h"
#include "base/text.h"
#include "http.h"
#include "install.h"
#include "staging.h"
#include "version.h"
#include <string.h>

enum { API_TIMEOUT_S = 10, DOWNLOAD_TIMEOUT_S = 120 };

bool update_check(Arena *a, UpdateInfo *out, Err *err) {
    static const char LATEST_API[] =
        "https://api.github.com/repos/KharalDipendra/AsusDisplay/releases/latest";
    static const HttpHeader ACCEPT = {"Accept", "application/vnd.github+json"};
    char *json = http_get(a, LATEST_API, &ACCEPT, 1, API_TIMEOUT_S, err);
    return json && update_parse(a, json, ASUSDISPLAY_VERSION, install_kind(a), out, err);
}

// ---- updates that are left to the user

static char *package_manager_hint(Arena *a, const UpdateInfo *u) {
    const char *exe = exe_path(a);
    if (exe && str_starts(exe, "/nix/store/"))
        return str_fmt(
            a,
            "AsusDisplay is managed by Nix. Update via your Nix flake/profile (e.g. `nix "
            "profile upgrade`) or download %s from %s.",
            u->tag, u->release_url);
    return str_fmt(a,
                   "AsusDisplay is managed by an external package manager (such as Nix or AUR). "
                   "Update via your package manager or download %s from %s.",
                   u->tag, u->release_url);
}

// Why this one cannot be installed from here, or NULL when it can.
static char *reason_to_do_it_by_hand(Arena *a, const UpdateInfo *u) {
    if (u->kind == INSTALL_PACKAGE_MANAGER) return package_manager_hint(a, u);
    if (!u->asset_name || !u->asset_url)
        return str_fmt(a,
                       "No matching %s asset found for release %s. Download it manually from %s.",
                       install_label(u->kind), u->tag, u->release_url);
    if (!u->sums_url)
        return str_fmt(a,
                       "Release %s does not publish SHA256SUMS.txt; skipping unverified update. "
                       "Download manually from %s.",
                       u->tag, u->release_url);
    return NULL;
}

// ---- installing

// The name comes from the network and becomes part of a path.
static bool is_plain_file_name(const char *name) {
    return *name && !str_eq(name, ".") && !str_eq(name, "..") && !strpbrk(name, "/\\:");
}

static char *published_hash(Arena *a, const UpdateInfo *u, Err *err) {
    char *sums = http_get(a, u->sums_url, NULL, 0, API_TIMEOUT_S, err);
    if (!sums) {
        fail_context(err, "failed to fetch SHA256SUMS.txt");
        return NULL;
    }
    char *hash = sums_find(a, sums, u->asset_name);
    if (!hash) fail(err, "checksum for %s not found in SHA256SUMS.txt", u->asset_name);
    return hash;
}

static bool download_verified(const UpdateInfo *u, const char *dest, const char *expected,
                              Err *err) {
    Sha256 hash;
    sha256_init(&hash);
    if (!http_download(u->asset_url, dest, DOWNLOAD_TIMEOUT_S, &hash, err)) return false;
    char actual[65];
    sha256_hex(&hash, actual);
    return str_eq(actual, expected)
           || fail(err, "SHA-256 verification failed for %s: expected %s, got %s", u->asset_name,
                   expected, actual);
}

bool update_apply(Arena *a, const UpdateInfo *u, bool relaunch_gui, bool interactive,
                  UpdateOutcome *out, Err *err) {
    char *reason = reason_to_do_it_by_hand(a, u);
    if (reason) {
        *out = (UpdateOutcome){.message = reason, .url = u->release_url};
        return true;
    }
    if (!release_url_allowed(u->asset_url) || !release_url_allowed(u->sums_url))
        return fail(err, "release download URL must use HTTPS on an official GitHub host");
    if (!is_plain_file_name(u->asset_name))
        return fail(err, "unsafe release asset filename: %s", u->asset_name);

    char *expected = published_hash(a, u, err);
    if (!expected) return false;
    char *stage = stage_make(a, err);
    if (!stage) return false;
    Download d = {u, stage, path_join(a, stage, u->asset_name), relaunch_gui, interactive};
    // An install that succeeds, or is left to the user, sees to the folder itself.
    bool ok = download_verified(u, d.file, expected, err) && install_download(a, &d, out, err);
    if (!ok) stage_remove(stage);
    return ok;
}
