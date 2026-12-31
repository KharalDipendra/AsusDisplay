#include "profiles.h"
#include "base/buf.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/file.h"
#include "base/number.h"
#include "base/text.h"
#include "base/utf8.h"
#include <stdlib.h>
#include <string.h>

// ---- making one

Profile profile_from(const char *name, const Model *model, const Snapshot *values) {
    Profile p = {.name = name, .model = model->name, .values = *values};
    for (int code = 0; code < 256; code++) {
        if (codes_have(&values->has, (u8)code) && snapshot_is_basic(model->line, (u8)code))
            snapshot_put(&p.asus, (u8)code, values->value[code]);
    }
    return p;
}

Profile profile_copy(Arena *a, const Profile *p) {
    Profile copy = *p;
    copy.name = str_dup(a, p->name);
    copy.model = str_dup(a, p->model);
    return copy;
}

// ---- names of files

char *profiles_dir(Arena *a) {
    char *dir = path_join(a, config_dir(a), "profiles");
    make_dirs(dir, NULL);
    return dir;
}

// Windows keeps these names for devices, whatever the extension.
static bool is_device_name(const char *s) {
    static const char *const DEVICES[] = {"CON", "PRN", "AUX", "NUL"};
    for (size_t i = 0; i < COUNT(DEVICES); i++)
        if (str_eqi(s, DEVICES[i])) return true;
    bool is_port = str_startsi(s, "COM") || str_startsi(s, "LPT");
    return is_port && strlen(s) == 4 && s[3] >= '1' && s[3] <= '9';
}

static bool is_safe_in_file_names(u32 c) {
    if (c >= 128) return false;
    int lower = to_lower((int)c);
    return is_digit(lower) || (lower >= 'a' && lower <= 'z') || c == '-' || c == ' ';
}

char *profile_file_name(Arena *a, const char *name) {
    Buf safe = {.arena = a};
    for (u32 c; (c = utf8_next(&name));)
        buf_putc(&safe, is_safe_in_file_names(c) ? (char)c : '_');
    char *s = buf_str(&safe);
    size_t len = safe.len;
    while (len && (s[len - 1] == ' ' || s[len - 1] == '_'))
        s[--len] = 0;
    while (*s == ' ' || *s == '_')
        s++;
    if (!*s) return str_dup(a, "profile");
    return is_device_name(s) ? str_fmt(a, "_%s", s) : s;
}

// ---- reading

// "0x10", "0X10" or "10": one or two hexadecimal digits. -1 for anything else.
static int parse_code(const char *key) {
    while (is_space((u8)*key))
        key++;
    if (key[0] == '0' && to_lower(key[1]) == 'x') key += 2;
    int code = 0, digits = 0;
    for (; digits < 3 && hex_digit((u8)*key) >= 0; key++, digits++)
        code = code << 4 | hex_digit((u8)*key);
    return digits >= 1 && digits <= 2 && is_blank(key) ? code : -1;
}

// Leaves out what is not a code with a value of 16 bits. When a code is there twice, such as "10"
// and "0x10", the later one in the order of the keys counts, so the object has to be sorted.
static void put_value(Snapshot *s, const char *key, i64 value) {
    int code = parse_code(key);
    if (code >= 0 && value >= 0 && value <= UINT16_MAX) snapshot_put(s, (u8)code, (u16)value);
}

// False if there is anything but whole numbers from `min` to `max`.
static bool read_values(Json *object, i64 min, i64 max, Snapshot *out) {
    if (!json_is(object, JSON_OBJECT)) return false;
    json_sort(object);
    JSON_EACH (item, object) {
        if (!json_is(item, JSON_INT) || item->i < min || item->i > max) return false;
        put_value(out, item->key, item->i);
    }
    return true;
}

// The program's own format. False if it is anything else, or damaged.
static bool read_own_format(const Json *j, Profile *out) {
    Fields f = fields_of(j);
    *out = (Profile){.name = field_str(&f, "name"), .model = field_str(&f, "model")};
    if (!f.ok || !read_values(json_get(j, "vcp_values"), 0, UINT16_MAX, &out->values)) return false;
    Json *asus = json_get(j, "asus_compat");
    return !asus || read_values(asus, INT32_MIN, INT32_MAX, &out->asus);
}

// ASUS DisplayWidget Center: {"ModelName": ..., "DisplayMode": ..., "vcp": {"10": "40"}}, or just
// the codes with nothing around them.
static void read_displaywidget(Arena *a, Json *j, const char *fallback_name, Profile *out) {
    const Json *model = json_get(j, "ModelName");
    if (!model) model = json_get(j, "model");
    const char *model_name = str_trim(a, json_str(model, ""));
    const char *mode = json_str(json_get(j, "DisplayMode"), "");
    *out = (Profile){
        .name = is_blank(mode) ? fallback_name : profile_file_name(a, mode),
        .model = *model_name ? model_name : "ASUS",
    };
    Json *codes = json_get(j, "vcp");
    if (!json_is(codes, JSON_OBJECT)) codes = j;
    json_sort(codes);
    JSON_EACH (item, codes) {
        i64 value = json_int(item, 0);
        bool is_number = json_is(item, JSON_INT)
                         || (json_is(item, JSON_STRING) && parse_number(item->s, &value));
        if (is_number) put_value(&out->values, item->key, value);
    }
    out->asus = out->values;
}

bool profile_parse(Arena *a, const char *json, const char *fallback_name, Profile *out, Err *err) {
    Json *j = json_parse(a, json, err);
    if (!j) return fail_context(err, "invalid profile JSON");
    if (!read_own_format(j, out)) {
        if (!json_is(j, JSON_OBJECT)) return fail(err, "invalid profile JSON: expected a map");
        read_displaywidget(a, j, fallback_name, out);
    }
    if (is_blank(out->name)) out->name = fallback_name;
    return codes_count(&out->values.has) || fail(err, "no VCP values found in profile JSON");
}

// ---- writing

static Json *values_json(Arena *a, const Snapshot *s) {
    Json *j = json_object(a);
    for (int code = 0; code < 256; code++) {
        if (codes_have(&s->has, (u8)code))
            json_set(j, str_fmt(a, "0x%02X", code), json_new_int(a, s->value[code]));
    }
    return j;
}

Json *profile_json(Arena *a, const Profile *p) {
    Json *j = json_object(a);
    json_set(j, "name", json_new_str(a, p->name));
    json_set(j, "model", json_new_str(a, p->model));
    json_set(j, "vcp_values", values_json(a, &p->values));
    json_set(j, "asus_compat", values_json(a, &p->asus));
    return j;
}

static Json *displaywidget_json(Arena *a, const Profile *p, ProductLine line) {
    Json *values = json_object(a), *j = json_object(a);
    for (int code = 0; code < 256; code++) {
        if (!codes_have(&p->values.has, (u8)code)) continue;
        const char *value = str_fmt(a, "%u", p->values.value[code]);
        json_set(values, str_fmt(a, "%02X", code), json_new_str(a, value));
    }
    json_set(j, "ModelName", json_new_str(a, p->model));
    json_set(j, "ProductLine", json_new_str(a, product_line_name(line)));
    json_set(j, "DisplayMode", json_new_str(a, p->name));
    json_set(j, "vcp", values);
    return j;
}

// ---- the profiles folder

static bool read_profile(Arena *a, const char *file, Profile *out) {
    return read_own_format(load_json(a, path_join(a, "profiles", file)), out);
}
static bool is_profile_file(const char *file) {
    return str_ends(file, ".json") && !str_eq(file, ".json");
}

// The path of the file that holds the profile with this name, or NULL. Usually it is called after
// the profile, but it may have been renamed.
static char *find_profile(Arena *a, const char *name, Profile *out) {
    const char *dir = profiles_dir(a), *usual = str_fmt(a, "%s.json", profile_file_name(a, name));
    if (read_profile(a, usual, out) && str_eqi(out->name, name)) return path_join(a, dir, usual);
    StrList files = list_dir(a, dir);
    for (size_t i = 0; i < files.len; i++) {
        const char *file = files.at[i];
        if (is_profile_file(file) && read_profile(a, file, out) && str_eqi(out->name, name))
            return path_join(a, dir, file);
    }
    return NULL;
}

static int by_name(const void *a, const void *b) {
    const Profile *x = a, *y = b;
    int order = str_cmpi(x->name, y->name);
    return order ? order : strcmp(x->name, y->name);
}

Profiles profiles_list(Arena *a) {
    StrList files = list_dir(a, profiles_dir(a));
    Profiles list = {.at = NEW_ARRAY(a, Profile, files.len)};
    for (size_t i = 0; i < files.len; i++) {
        if (is_profile_file(files.at[i]) && read_profile(a, files.at[i], &list.at[list.count]))
            list.count++;
    }
    if (list.count) qsort(list.at, list.count, sizeof *list.at, by_name);
    return list;
}

bool profile_load(Arena *a, const char *name, Profile *out, Err *err) {
    return find_profile(a, name, out) || fail(err, "profile '%s' not found", name);
}

// Different names can come to the same file name: every name in Cyrillic does. Then the second
// profile gets a number, and the first stays.
static char *free_path(Arena *a, const char *name) {
    const char *file = profile_file_name(a, name);
    char *path = path_join(a, profiles_dir(a), str_fmt(a, "%s.json", file));
    for (u32 i = 2; path_exists(path); i++)
        path = path_join(a, profiles_dir(a), str_fmt(a, "%s-%u.json", file, i));
    return path;
}

char *profile_save(Arena *a, const Profile *p, Err *err) {
    Profile old;
    char *path = find_profile(a, p->name, &old);
    if (!path) path = free_path(a, p->name);
    return profile_export(p, path, err) ? path : NULL;
}

bool profile_delete(const char *name, Err *err) {
    Arena t = {0};
    Profile ignored;
    const char *path = find_profile(&t, name, &ignored);
    bool ok = path ? remove_file(path) || fail_system(err, path, system_error())
                   : fail(err, "profile '%s' not found", name);
    arena_release(&t);
    return ok;
}

// ---- files of the user's choice

bool profile_export(const Profile *p, const char *path, Err *err) {
    Arena t = {0};
    bool ok = write_json(path, profile_json(&t, p), err);
    arena_release(&t);
    return ok;
}

bool profile_export_displaywidget(const Profile *p, ProductLine line, const char *path, Err *err) {
    Arena t = {0};
    bool ok = write_json(path, displaywidget_json(&t, p, line), err);
    arena_release(&t);
    return ok;
}

// What a profile is called when the file does not say: like the file, without its extension.
static const char *name_from_path(Arena *a, const char *path) {
    const char *file = path_name(path), *dot = strrchr(file, '.');
    size_t len = dot && dot > file ? (size_t)(dot - file) : strlen(file);
    return profile_file_name(a, str_dupn(a, file, len));
}

bool profile_import(Arena *a, const char *path, Profile *out, Err *err) {
    // A real one has a few kilobytes, and a huge one would keep the app busy for minutes.
    enum { TOO_LARGE = 256 * 1024 };
    Bytes file;
    if (!read_bytes(a, path, &file, err)) return fail_context(err, "%s", path);
    if (file.len > TOO_LARGE) return fail(err, "%s: too large for a profile", path);
    if (!utf8_valid(&file)) return fail(err, "%s: stream did not contain valid UTF-8", path);
    return profile_parse(a, (const char *)file.ptr, name_from_path(a, path), out, err)
           && profile_save(a, out, err);
}
