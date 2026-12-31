#include "release.h"
#include "base/str_list.h"
#include "base/text.h"
#include "http.h"
#include "version_compare.h"
#include <string.h>

// ---- kinds of installation

// The release file for each kind is called `prefix`, the version, `suffix`. A file with only the
// right `ending` will do if that one is missing. None of them for a kind without a file.
typedef struct {
    const char *id, *label;
    const char *prefix, *suffix, *ending;
    bool uses_tag; // "v1.2.2" and not "1.2.2" in the name
} InstallInfo;

// clang-format off
static const InstallInfo INSTALLS[] = {
    [INSTALL_WINDOWS_SETUP]    = {"windows-installer", "Windows Installer",
                                  "AsusDisplay-", "-Setup-x86_64.exe", "-Setup-x86_64.exe", false},
    [INSTALL_WINDOWS_PORTABLE] = {"windows-portable", "Windows Portable",
                                  "asusdisplay-", "-windows-x86_64.zip", "-windows-x86_64.zip", true},
    [INSTALL_APPIMAGE]         = {"linux-app-image", "Linux AppImage",
                                  "AsusDisplay-", "-x86_64.AppImage", ".AppImage", false},
    [INSTALL_DEB]              = {"linux-deb", "Debian/Ubuntu (.deb)",
                                  "asusdisplay_", "_amd64.deb", "_amd64.deb", false},
    [INSTALL_TARBALL]          = {"linux-tarball", "Linux Tarball",
                                  "asusdisplay-", "-linux-x86_64.tar.gz", "-linux-x86_64.tar.gz", true},
    [INSTALL_PACKAGE_MANAGER]  = {.id = "external-package-manager",
                                  .label = "External Package Manager"},
};
// clang-format on

const char *install_label(InstallKind kind) {
    return INSTALLS[kind].label;
}
const char *install_id(InstallKind kind) {
    return INSTALLS[kind].id;
}

// ---- reading the description

static const char LATEST_PAGE[] = "https://github.com/KharalDipendra/AsusDisplay/releases/latest";

typedef struct {
    const char *name, *url;
    u64 size;
} Asset;
typedef struct {
    Asset *at;
    size_t count;
} Assets;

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
    if (!json_is(j, JSON_OBJECT)) return invalid_release(err, "expected objects in", "assets");
    const Json *size = json_get(j, "size");
    if (size && (!json_is(size, JSON_INT) || size->i < 0))
        return invalid_release(err, "expected a file size in", "size");
    out->size = size ? (u64)size->i : 0;
    return read_text_field(j, "name", &out->name, err)
           && read_text_field(j, "browser_download_url", &out->url, err);
}
static bool read_assets(Arena *a, const Json *release, Assets *out, Err *err) {
    *out = (Assets){0};
    const Json *list = json_get(release, "assets");
    if (!list) return true;
    if (!json_is(list, JSON_ARRAY)) return invalid_release(err, "expected a list in", "assets");
    out->at = NEW_ARRAY(a, Asset, list->count);
    JSON_EACH (item, list)
        if (!read_asset(item, &out->at[out->count++], err)) return false;
    return true;
}

static const Asset *asset_for_kind(Arena *a, const Assets *assets, const UpdateInfo *u) {
    const InstallInfo *install = &INSTALLS[u->kind];
    if (!install->ending) return NULL;
    const char *version = install->uses_tag ? u->tag : u->latest;
    char *name = str_fmt(a, "%s%s%s", install->prefix, version, install->suffix);
    for (size_t i = 0; i < assets->count; i++)
        if (str_eq(assets->at[i].name, name)) return &assets->at[i];
    for (size_t i = 0; i < assets->count; i++)
        if (str_ends(assets->at[i].name, install->ending)) return &assets->at[i];
    return NULL;
}

static void choose_files(Arena *a, const Assets *assets, UpdateInfo *u) {
    const Asset *asset = asset_for_kind(a, assets, u);
    if (asset) {
        u->asset_name = asset->name;
        u->asset_url = asset->url;
        u->asset_size = asset->size;
    }
    for (size_t i = 0; i < assets->count && !u->sums_url; i++)
        if (str_eqi(assets->at[i].name, "SHA256SUMS.txt")) u->sums_url = assets->at[i].url;
}

bool update_parse(Arena *a, const char *json, const char *current, InstallKind kind,
                  UpdateInfo *out, Err *err) {
    const Json *release = json_parse(a, json, err);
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
    Assets assets;
    if (!read_assets(a, release, &assets, err)) return false;
    tag = str_trim(a, tag);
    if (!*tag) return fail(err, "GitHub release missing tag_name");

    bool has_v = *tag == 'v' || *tag == 'V';
    *out = (UpdateInfo){
        .current = str_dup(a, current),
        .latest = has_v ? tag + 1 : tag,
        .tag = tag,
        .release_url = *page ? page : LATEST_PAGE,
        .notes = json_str(notes, ""),
        .kind = kind,
    };
    out->available = version_is_newer(current, out->latest);
    choose_files(a, &assets, out);
    return true;
}

UpdateInfo update_copy(Arena *a, const UpdateInfo *u) {
    UpdateInfo copy = *u;
    const char **texts[] = {&copy.current, &copy.latest,     &copy.tag,       &copy.release_url,
                            &copy.notes,   &copy.asset_name, &copy.asset_url, &copy.sums_url};
    for (size_t i = 0; i < COUNT(texts); i++)
        *texts[i] = str_dup(a, *texts[i]);
    return copy;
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

// ---- safety

bool release_url_allowed(const char *url) {
    static const char *const HOSTS[] = {"github.com", "objects.githubusercontent.com",
                                        "release-assets.githubusercontent.com"};
    Arena t = {0};
    Url u;
    bool allowed = false;
    if (url_parse(&t, url, &u, NULL) && u.https && u.port == 443)
        for (size_t i = 0; i < COUNT(HOSTS); i++)
            allowed |= str_eqi(u.host, HOSTS[i]);
    arena_release(&t);
    return allowed;
}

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
