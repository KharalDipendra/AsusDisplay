#include "update.h"
#include "base/clock.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/process.h"
#include "base/random.h"
#include "base/sha256.h"
#include "base/text.h"
#include "base/thread.h"
#include "bus/http.h"
#include "install.h"
#include "version.h"
#include <string.h>

#define REPOSITORY "KharalDipendra/AsusDisplay"
static const char LATEST_API[] = "https://api.github.com/repos/" REPOSITORY "/releases/latest";
static const char LATEST_PAGE[] = "https://github.com/" REPOSITORY "/releases/latest";
enum { API_TIMEOUT_S = 10, DOWNLOAD_TIMEOUT_S = 120 };

// ---- kinds of installation

// A release file is called `prefix`, the version, `suffix`. A file with only the right `ending`
// will do if that one is missing.
typedef struct {
    const char *id, *label;
    const char *prefix, *suffix, *ending;
    bool uses_tag; // "v1.2.2" instead of "1.2.2" in the name
} InstallInfo;

static const InstallInfo INSTALLS[] = {
    [INSTALL_WINDOWS_SETUP] = {"windows-installer", "Windows Installer", "AsusDisplay-",
                               "-Setup-x86_64.exe", "-Setup-x86_64.exe", false},
    [INSTALL_WINDOWS_PORTABLE] = {"windows-portable", "Windows Portable", "asusdisplay-",
                                  "-windows-x86_64.zip", "-windows-x86_64.zip", true},
    [INSTALL_APPIMAGE] = {"linux-app-image", "Linux AppImage", "AsusDisplay-", "-x86_64.AppImage",
                          ".AppImage", false},
    [INSTALL_DEB] = {"linux-deb", "Debian/Ubuntu (.deb)", "asusdisplay_", "_amd64.deb",
                     "_amd64.deb", false},
    [INSTALL_TARBALL] = {"linux-tarball", "Linux Tarball", "asusdisplay-", "-linux-x86_64.tar.gz",
                         "-linux-x86_64.tar.gz", true},
    [INSTALL_PACKAGE_MANAGER] = {.id = "external-package-manager",
                                 .label = "External Package Manager"},
};
const char *install_label(InstallKind k) {
    return INSTALLS[k].label;
}
const char *install_id(InstallKind k) {
    return INSTALLS[k].id;
}

#ifdef _WIN32
static InstallKind detect_install_kind(Arena *a) {
    const char *exe = exe_path(a);
    if (!exe) return INSTALL_WINDOWS_PORTABLE;
    return path_is_file(path_join(a, path_folder(a, exe), "unins000.exe"))
               ? INSTALL_WINDOWS_SETUP
               : INSTALL_WINDOWS_PORTABLE;
}
#else
static InstallKind detect_install_kind(Arena *a) {
    if (env_get(a, "APPIMAGE")) return INSTALL_APPIMAGE;
    const char *exe = exe_path(a);
    if (exe && str_starts(exe, "/nix/store/")) return INSTALL_PACKAGE_MANAGER;
    const char *status = run_command(
        a, (const char *[]){"dpkg-query", "-W", "-f=${Status}", "asusdisplay", NULL});
    if (status && strstr(status, "install ok installed")) return INSTALL_DEB;
    if (run_command(a, (const char *[]){"pacman", "-Qq", "asusdisplay", NULL}))
        return INSTALL_PACKAGE_MANAGER;
    return INSTALL_TARBALL;
}
#endif

InstallKind install_kind(void) {
    static Mutex lock = MUTEX_INIT;
    static bool known;
    static InstallKind kind;
    mutex_lock(&lock);
    if (!known) {
        Arena t = {0};
        kind = detect_install_kind(&t);
        known = true;
        arena_release(&t);
    }
    InstallKind result = kind;
    mutex_unlock(&lock);
    return result;
}

// ---- versions

typedef struct {
    const char *at;
    size_t len;
} Span;
typedef struct {
    u64 number[3];
    Span pre;
} Version; // empty `pre`: not a pre-release

static bool span_number(Span s, u64 *out) {
    *out = 0;
    for (size_t i = 0; i < s.len; i++) {
        if (!is_digit((u8)s.at[i])) return false;
        u64 digit = (u64)(s.at[i] - '0');
        if (*out > (UINT64_MAX - digit) / 10) return false;
        *out = *out * 10 + digit;
    }
    return s.len > 0;
}
// Cuts the text before the next `separator` off the front of `rest`.
static Span span_take(Span *rest, char separator) {
    const char *hit = rest->len ? memchr(rest->at, separator, rest->len) : NULL;
    Span part = {rest->at, hit ? (size_t)(hit - rest->at) : rest->len};
    size_t used = part.len + (hit != NULL);
    *rest = (Span){rest->at + used, rest->len - used};
    return part;
}
static size_t span_count(Span s, char c) {
    size_t n = 0;
    for (size_t i = 0; i < s.len; i++)
        n += s.at[i] == c;
    return n;
}

// Semantic versioning, with an optional "v" in front and missing parts read as 0. Build metadata
// after "+" does not count.
static bool version_parse(const char *text, Version *out) {
    *out = (Version){0};
    while (is_space((u8)*text))
        text++;
    if (*text == 'v' || *text == 'V') text++;
    Span rest = {text, strcspn(text, "+")};
    if (!text[rest.len])
        while (rest.len && is_space((u8)text[rest.len - 1]))
            rest.len--;
    Span numbers = span_take(&rest, '-');
    if (numbers.at + numbers.len < rest.at && !rest.len) return false; // "1.0.0-"
    out->pre = rest;
    size_t dots = span_count(numbers, '.');
    if (dots > 2) return false;
    for (size_t i = 0; i <= dots; i++)
        if (!span_number(span_take(&numbers, '.'), &out->number[i])) return false;
    return true;
}

static int compare_u64(u64 a, u64 b) {
    return (a > b) - (a < b);
}
static int compare_text(Span a, Span b) {
    int d = memcmp(a.at, b.at, MIN(a.len, b.len));
    return d ? (d > 0) - (d < 0) : compare_u64(a.len, b.len);
}
static int compare_identifier(Span a, Span b) {
    u64 na, nb;
    bool a_number = span_number(a, &na), b_number = span_number(b, &nb);
    if (a_number && b_number) return compare_u64(na, nb);
    if (a_number != b_number) return a_number ? -1 : 1; // numbers sort before words
    return compare_text(a, b);
}
static int compare_prerelease(Span a, Span b) {
    if (!a.len || !b.len)
        return (a.len == 0) - (b.len == 0); // a release is newer than its pre-releases
    size_t a_dots = span_count(a, '.'), b_dots = span_count(b, '.');
    for (size_t i = 0; i <= MIN(a_dots, b_dots); i++) {
        int d = compare_identifier(span_take(&a, '.'), span_take(&b, '.'));
        if (d) return d;
    }
    return compare_u64(a_dots, b_dots);
}

int version_compare(const char *a, const char *b) {
    Version va, vb;
    bool a_ok = version_parse(a, &va), b_ok = version_parse(b, &vb);
    if (!a_ok || !b_ok) return a_ok - b_ok;
    for (size_t i = 0; i < COUNT(va.number); i++) {
        int d = compare_u64(va.number[i], vb.number[i]);
        if (d) return d;
    }
    return compare_prerelease(va.pre, vb.pre);
}
bool version_is_newer(const char *current, const char *latest) {
    Version unused;
    return version_parse(current, &unused) && version_parse(latest, &unused)
           && version_compare(latest, current) > 0;
}

// ---- reading a release

bool release_url_allowed(const char *url) {
    static const char *const hosts[] = {"github.com", "objects.githubusercontent.com",
                                        "release-assets.githubusercontent.com"};
    Arena t = {0};
    Url u;
    bool ok = url_parse(&t, url, &u, NULL) && u.https && u.port == 443, known = false;
    for (size_t i = 0; ok && i < COUNT(hosts); i++)
        known |= str_eqi(u.host, hosts[i]);
    arena_release(&t);
    return ok && known;
}

typedef struct {
    const char *name, *url;
    u64 size;
} Asset;

static bool invalid_release(Err *err, const char *problem, const char *field) {
    return fail(err, "invalid GitHub release JSON: %s `%s`", problem, field);
}
static bool read_text_field(const Json *object, const char *key, const char **out, Err *err) {
    const Json *value = json_get(object, key);
    if (!value) return invalid_release(err, "missing field", key);
    *out = json_str(value, NULL);
    return *out || invalid_release(err, "expected a string in", key);
}
static bool read_asset(const Json *j, Asset *out, Err *err) {
    const Json *size = json_get(j, "size");
    if (!json_is(j, JSON_OBJECT)) return invalid_release(err, "expected objects in", "assets");
    if (size && (!json_is(size, JSON_INT) || size->i < 0))
        return invalid_release(err, "expected a file size in", "size");
    out->size = size ? (u64)size->i : 0;
    return read_text_field(j, "name", &out->name, err)
           && read_text_field(j, "browser_download_url", &out->url, err);
}
static bool read_assets(Arena *a, const Json *release, Asset **out, size_t *count, Err *err) {
    const Json *list = json_get(release, "assets");
    *count = 0;
    if (!list) return true;
    if (!json_is(list, JSON_ARRAY)) return invalid_release(err, "expected a list in", "assets");
    *out = NEW_ARRAY(a, Asset, list->count);
    JSON_EACH (item, list)
        if (!read_asset(item, &(*out)[(*count)++], err)) return false;
    return true;
}

static const Asset *pick_asset(Arena *a, const Asset *assets, size_t count, InstallKind kind,
                               const char *tag, const char *version) {
    const InstallInfo *install = &INSTALLS[kind];
    if (!install->ending) return NULL;
    char *name = str_fmt(a, "%s%s%s", install->prefix, install->uses_tag ? tag : version,
                         install->suffix);
    for (size_t i = 0; i < count; i++)
        if (str_eq(assets[i].name, name)) return &assets[i];
    for (size_t i = 0; i < count; i++)
        if (str_ends(assets[i].name, install->ending)) return &assets[i];
    return NULL;
}

bool update_parse(Arena *a, const char *json, const char *current, InstallKind kind,
                  UpdateInfo *out, Err *err) {
    Json *release = json_parse(a, json, err);
    if (!release) return fail_context(err, "invalid GitHub release JSON");
    if (!json_is(release, JSON_OBJECT))
        return fail(err, "invalid GitHub release JSON: expected an object");
    const char *tag, *page = "";
    if (!read_text_field(release, "tag_name", &tag, err)) return false;
    if (json_get(release, "html_url") && !read_text_field(release, "html_url", &page, err))
        return false;
    const Json *notes = json_get(release, "body");
    if (notes && notes->kind != JSON_NULL && notes->kind != JSON_STRING)
        return invalid_release(err, "expected a string in", "body");
    Asset *assets = NULL;
    size_t count;
    if (!read_assets(a, release, &assets, &count, err)) return false;

    tag = str_trim(a, tag);
    if (!*tag) return fail(err, "GitHub release missing tag_name");
    const char *version = tag + (*tag == 'v' || *tag == 'V');
    *out = (UpdateInfo){
        .current = str_dup(a, current),
        .latest = version,
        .tag = tag,
        .release_url = *page ? page : LATEST_PAGE,
        .notes = json_str(notes, ""),
        .kind = kind,
        .available = version_is_newer(current, version),
    };
    const Asset *asset = pick_asset(a, assets, count, kind, tag, version);
    if (asset) {
        out->asset_name = asset->name;
        out->asset_url = asset->url;
        out->asset_size = asset->size;
    }
    for (size_t i = 0; i < count && !out->sums_url; i++)
        if (str_eqi(assets[i].name, "SHA256SUMS.txt")) out->sums_url = assets[i].url;
    return true;
}

bool update_check(Arena *a, UpdateInfo *out, Err *err) {
    static const HttpHeader accept = {"Accept", "application/vnd.github+json"};
    char *json = http_get(a, LATEST_API, &accept, 1, API_TIMEOUT_S, err);
    return json && update_parse(a, json, ASUSDISPLAY_VERSION, install_kind(), out, err);
}

Json *update_json(Arena *a, const UpdateInfo *u) {
    Json *j = json_object(a);
    json_set(j, "current_version", json_new_str(a, u->current));
    json_set(j, "latest_version", json_new_str(a, u->latest));
    json_set(j, "tag", json_new_str(a, u->tag));
    json_set(j, "release_url", json_new_str(a, u->release_url));
    json_set(j, "notes", json_new_str(a, u->notes));
    json_set(j, "update_available", json_new_bool(a, u->available));
    json_set(j, "install_kind", json_new_str(a, install_id(u->kind)));
    json_set(j, "asset_name", json_new_str(a, u->asset_name));
    json_set(j, "asset_url", json_new_str(a, u->asset_url));
    json_set(j, "asset_size", u->asset_name ? json_new_int(a, (i64)u->asset_size) : json_null(a));
    json_set(j, "sha256sums_url", json_new_str(a, u->sums_url));
    return j;
}

// ---- checksums

enum { SHA256_HEX_LEN = 64 };

// "<hash>  <file>", where the file may be written as "*file" or "./file".
static bool sums_line_matches(const char *line, const char *file) {
    if (strspn(line, "0123456789abcdefABCDEF") != SHA256_HEX_LEN
        || !is_space((u8)line[SHA256_HEX_LEN]))
        return false;
    const char *name = line + SHA256_HEX_LEN;
    while (is_space((u8)*name))
        name++;
    while (*name == '*')
        name++;
    if (str_starts(name, "./")) name += 2;
    return str_eq(name, file);
}
char *sums_find(Arena *a, const char *sums, const char *file) {
    StrList lines = str_split(a, sums, '\n');
    for (size_t i = 0; i < lines.len; i++) {
        char *line = str_trim(a, lines.at[i]);
        if (sums_line_matches(line, file)) return str_lower(a, str_dupn(a, line, SHA256_HEX_LEN));
    }
    return NULL;
}

// ---- installing

bool ask_for_manual_update(UpdateOutcome *out, const UpdateInfo *u, const char *message) {
    *out = (UpdateOutcome){.restarting = false, .message = message, .url = u->release_url};
    return true;
}
bool updated(UpdateOutcome *out, const char *message) {
    *out = (UpdateOutcome){.restarting = true, .message = message};
    return true;
}

static char *package_manager_hint(Arena *a, const UpdateInfo *u) {
    const char *exe = exe_path(a);
    if (exe && str_starts(exe, "/nix/store/"))
        return str_fmt(
            a,
            "AsusDisplay is managed by Nix. Update via your Nix flake/profile (e.g. `nix profile upgrade`) or download %s from %s.",
            u->tag, u->release_url);
    return str_fmt(a,
                   "AsusDisplay is managed by an external package manager (such as Nix or AUR). "
                   "Update via your package manager or download %s from %s.",
                   u->tag, u->release_url);
}

// The name comes from the network and becomes part of a path.
static bool is_plain_file_name(const char *name) {
    return *name && !str_eq(name, ".") && !str_eq(name, "..") && !name[strcspn(name, "/\\:")];
}

static char *make_stage(Arena *a, Err *err) {
    char *base = stage_base(a, err);
    for (int attempt = 0; base && attempt < 16; attempt++) {
        u64 random;
        if (!random_bytes(&random, sizeof random)) random = now_us();
        char *dir = path_join(a, base, str_fmt(a, "upd-%016llx", (unsigned long long)random));
        bool exists = false;
        if (stage_make(dir, &exists, err)) return dir;
        if (!exists) {
            fail_context(err, "cannot create %s", dir);
            return NULL;
        }
    }
    if (base) fail(err, "unable to allocate unique staging directory");
    return NULL;
}

static void hash_chunk(void *hash, const u8 *data, size_t len) {
    sha256_add(hash, data, len);
}

static bool download_verified(const UpdateInfo *u, const char *dest, const char *expected,
                              Err *err) {
    Sha256 hash;
    char actual[65];
    sha256_init(&hash);
    if (!http_download(u->asset_url, dest, DOWNLOAD_TIMEOUT_S, hash_chunk, &hash, err))
        return false;
    sha256_hex(&hash, actual);
    return str_eq(actual, expected)
           || fail(err, "SHA-256 verification failed for %s: expected %s, got %s", u->asset_name,
                   expected, actual);
}

bool update_apply(Arena *a, const UpdateInfo *u, bool relaunch_gui, bool interactive,
                  UpdateOutcome *out, Err *err) {
    if (u->kind == INSTALL_PACKAGE_MANAGER)
        return ask_for_manual_update(out, u, package_manager_hint(a, u));
    if (!u->asset_name || !u->asset_url)
        return ask_for_manual_update(
            out, u,
            str_fmt(a, "No matching %s asset found for release %s. Download it manually from %s.",
                    install_label(u->kind), u->tag, u->release_url));
    if (!u->sums_url)
        return ask_for_manual_update(
            out, u,
            str_fmt(a,
                    "Release %s does not publish SHA256SUMS.txt; skipping unverified update. "
                    "Download manually from %s.",
                    u->tag, u->release_url));
    if (!release_url_allowed(u->asset_url) || !release_url_allowed(u->sums_url))
        return fail(err, "release download URL must use HTTPS on an official GitHub host");
    if (!is_plain_file_name(u->asset_name))
        return fail(err, "unsafe release asset filename: %s", u->asset_name);

    char *sums = http_get(a, u->sums_url, NULL, 0, API_TIMEOUT_S, err);
    if (!sums) return fail_context(err, "failed to fetch SHA256SUMS.txt");
    char *expected = sums_find(a, sums, u->asset_name);
    if (!expected) return fail(err, "checksum for %s not found in SHA256SUMS.txt", u->asset_name);

    char *stage = make_stage(a, err);
    if (!stage) return false;
    char *asset = path_join(a, stage, u->asset_name);
    if (!download_verified(u, asset, expected, err)) {
        stage_remove(stage);
        return false;
    }
    return apply_download(a, u, stage, asset, relaunch_gui, interactive, out, err);
}
