#include "profiles.h"
#include "../base/fields.h"
#include "../platform/platform.h"
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#endif

// ---------------------------------------------------------------- names and codes

char *profiles_dir(Arena *a) {
    char *dir = path_join(a, config_dir(a), "profiles");
    make_dirs(dir, NULL);
    return dir;
}

// Windows keeps these names for devices, with any extension.
static bool is_device_name(const char *s) {
    if (str_eqi(s, "CON") || str_eqi(s, "PRN") || str_eqi(s, "AUX") || str_eqi(s, "NUL")) return true;
    return strlen(s) == 4 && (str_startsi(s, "COM") || str_startsi(s, "LPT")) && s[3] >= '1' && s[3] <= '9';
}

char *profile_file_name(Arena *a, const char *name) {
    Buf safe = {.arena = a};
    for (u32 c; (c = utf8_next(&name));) {
        bool allowed = is_digit((int)c) || (c < 128 && to_lower((int)c) >= 'a' && to_lower((int)c) <= 'z') || c == '-' || c == ' ';
        buf_putc(&safe, allowed ? (char)c : '_');
    }
    char *s = buf_str(&safe);
    size_t n = safe.len;
    while (n && (s[n - 1] == ' ' || s[n - 1] == '_')) s[--n] = 0;
    while (*s == ' ' || *s == '_') s++;
    if (!*s) return str_dup(a, "profile");
    return is_device_name(s) ? str_fmt(a, "_%s", s) : s;
}

// "0x10", "0X10" or "10": one or two hexadecimal digits. -1 for anything else.
static int parse_code(const char *key) {
    while (is_space((u8)*key)) key++;
    if (key[0] == '0' && to_lower(key[1]) == 'x') key += 2;
    int code = 0, digits = 0;
    for (; digits < 3; key++, digits++) {
        int c = to_lower((u8)*key);
        if (is_digit(c)) code = code * 16 + c - '0';
        else if (c >= 'a' && c <= 'f') code = code * 16 + c - 'a' + 10;
        else break;
    }
    return digits >= 1 && digits <= 2 && is_blank(key) ? code : -1;
}

// ---------------------------------------------------------------- reading

// Values by code, the common form of everything that is captured or imported.
typedef struct { bool has[256]; i64 value[256]; } CodeValues;
static void put_code(CodeValues *v, u8 code, i64 value) { v->has[code] = true; v->value[code] = value; }

static ProfileValue *list_codes(Arena *a, const CodeValues *v, size_t *count) {
    ProfileValue *list = NEW_ARRAY(a, ProfileValue, 256);
    *count = 0;
    for (int code = 0; code < 256; code++) {
        if (v->has[code]) list[(*count)++] = (ProfileValue){str_fmt(a, "0x%02X", code), v->value[code]};
    }
    return list;
}

// An object of whole numbers, sorted by name. False if one is not a number or out of range.
static bool read_values(Arena *a, Json *object, i64 min, i64 max, ProfileValue **out, size_t *count) {
    if (!json_is(object, JSON_OBJECT)) return false;
    json_sort(object);
    *out = NEW_ARRAY(a, ProfileValue, object->count);
    *count = 0;
    JSON_EACH(item, object) {
        if (item->kind != JSON_INT || item->i < min || item->i > max) return false;
        (*out)[(*count)++] = (ProfileValue){item->key, item->i};
    }
    return true;
}

// The program's own format. False if it is anything else, or damaged.
static bool read_native(Arena *a, const Json *j, Profile *out) {
    Fields f = fields_of(j);
    *out = (Profile){.name = field_str(&f, "name"), .model = field_str(&f, "model")};
    Json *asus = json_get(j, "asus_compat");
    return f.ok && read_values(a, json_get(j, "vcp_values"), 0, UINT16_MAX, &out->values, &out->value_count)
        && (!asus || read_values(a, asus, INT32_MIN, INT32_MAX, &out->asus, &out->asus_count));
}

// ASUS DisplayWidget Center: {"ModelName", "DisplayMode", "vcp": {"10": "40"}}, or just the codes without anything around them.
static void read_dwc(Arena *a, Json *j, const char *fallback_name, Profile *out) {
    const Json *model = json_get(j, "ModelName");
    if (!model) model = json_get(j, "model");
    const char *model_name = str_trim(a, json_str(model, ""));
    const char *mode = json_str(json_get(j, "DisplayMode"), "");
    Json *codes = json_get(j, "vcp");
    if (!json_is(codes, JSON_OBJECT)) codes = j;
    json_sort(codes);  // when a code is there twice ("10" and "0x10") the last name in this order counts

    CodeValues values = {0}, asus = {0};
    JSON_EACH(item, codes) {
        int code = parse_code(item->key);
        i64 value = json_int(item, 0);
        if (code < 0 || (item->kind != JSON_INT && !(item->kind == JSON_STRING && parse_number(item->s, &value)))) continue;
        if (value >= 0 && value <= UINT16_MAX) put_code(&values, (u8)code, value);
        if (value >= INT32_MIN && value <= INT32_MAX) put_code(&asus, (u8)code, value);
    }
    out->name = is_blank(mode) ? fallback_name : profile_file_name(a, mode);
    out->model = *model_name ? model_name : "ASUS";
    out->values = list_codes(a, &values, &out->value_count);
    out->asus = list_codes(a, &asus, &out->asus_count);
}

bool profile_parse(Arena *a, const char *json, const char *fallback_name, Profile *out, Err *err) {
    Json *j = json_parse(a, json, err);
    if (!j) return fail_context(err, "invalid profile JSON");
    if (read_native(a, j, out)) {
        if (is_blank(out->name)) out->name = fallback_name;
    } else {
        if (j->kind != JSON_OBJECT) return fail(err, "invalid profile JSON: expected a map");
        read_dwc(a, j, fallback_name, out);
    }
    return out->value_count || fail(err, "no VCP values found in profile JSON");
}

// ---------------------------------------------------------------- the profiles folder

static bool read_profile(Arena *a, const char *file, Profile *out) {
    return read_native(a, load_json(a, path_join(a, "profiles", file)), out);
}
static bool is_profile_file(const char *file) { return str_ends(file, ".json") && strlen(file) > 5; }

// The file that holds the profile with this name, or NULL. Usually it is called after the profile, but it may have been renamed.
static const char *find_profile(Arena *a, const char *name, Profile *out) {
    const char *dir = profiles_dir(a), *usual = str_fmt(a, "%s.json", profile_file_name(a, name));
    if (read_profile(a, usual, out) && str_eqi(out->name, name)) return path_join(a, dir, usual);
    StrList files = list_dir(a, dir);
    for (size_t i = 0; i < files.len; i++) {
        const char *file = files.at[i];
        if (is_profile_file(file) && read_profile(a, file, out) && str_eqi(out->name, name)) return path_join(a, dir, file);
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
        if (is_profile_file(files.at[i]) && read_profile(a, files.at[i], &list.at[list.count])) list.count++;
    }
    if (list.count) qsort(list.at, list.count, sizeof *list.at, by_name);
    return list;
}

bool profile_load(Arena *a, const char *name, Profile *out, Err *err) {
    return find_profile(a, name, out) || fail(err, "profile '%s' not found", name);
}

static const char *last_system_error(Arena *a) {
#ifdef _WIN32
    DWORD code = GetLastError();
    return str_fmt(a, "%s (os error %lu)", win_error_text(a, code), code);
#else
    return str_fmt(a, "%s (os error %d)", strerror(errno), errno);
#endif
}

bool profile_delete(const char *name, Err *err) {
    Arena t = {0};
    Profile ignored;
    const char *path = find_profile(&t, name, &ignored);
    bool ok = path ? remove_file(path) || fail(err, "%s: %s", path, last_system_error(&t)) : fail(err, "profile '%s' not found", name);
    arena_release(&t);
    return ok;
}

// ---------------------------------------------------------------- writing

static Json *values_json(Arena *a, const ProfileValue *values, size_t count) {
    Json *j = json_object(a);
    for (size_t i = 0; i < count; i++) json_set(j, values[i].key, json_new_int(a, values[i].value));
    return j;
}

Json *profile_json(Arena *a, const Profile *p) {
    Json *j = json_object(a);
    json_set(j, "name", json_new_str(a, p->name));
    json_set(j, "model", json_new_str(a, p->model));
    json_set(j, "vcp_values", values_json(a, p->values, p->value_count));
    json_set(j, "asus_compat", values_json(a, p->asus, p->asus_count));
    return j;
}

bool profile_export(const Profile *p, const char *path, Err *err) {
    Arena t = {0};
    bool ok = write_json(path, profile_json(&t, p), err);
    arena_release(&t);
    return ok;
}

char *profile_save(Arena *a, const Profile *p, Err *err) {
    char *path = path_join(a, profiles_dir(a), str_fmt(a, "%s.json", profile_file_name(a, p->name)));
    return profile_export(p, path, err) ? path : NULL;
}

bool profile_export_dwc(const Profile *p, ProductLine line, const char *path, Err *err) {
    Arena t = {0};
    CodeValues values = {0};
    for (size_t i = 0; i < p->value_count; i++) {
        int code = parse_code(p->values[i].key);
        if (code >= 0) put_code(&values, (u8)code, p->values[i].value);
    }
    Json *vcp = json_object(&t), *j = json_object(&t);
    for (int code = 0; code < 256; code++) {
        if (!values.has[code]) continue;
        json_set(vcp, str_fmt(&t, "%02X", code), json_new_str(&t, str_fmt(&t, "%lld", (long long)values.value[code])));
    }
    json_set(j, "ModelName", json_new_str(&t, p->model));
    json_set(j, "ProductLine", json_new_str(&t, product_line_name(line)));
    json_set(j, "DisplayMode", json_new_str(&t, p->name));
    json_set(j, "vcp", vcp);
    bool ok = write_json(path, j, err);
    arena_release(&t);
    return ok;
}

bool profile_import(Arena *a, const char *path, Profile *out, Err *err) {
    enum { TOO_LARGE = 256 * 1024 };  // a real one has a few kilobytes, and a huge one would keep the app busy for minutes
    Bytes file;
    if (!read_bytes(a, path, &file, err)) return fail_context(err, "%s", path);
    if (file.len > TOO_LARGE) return fail(err, "%s: too large for a profile", path);
    const char *text = (const char *)file.ptr;
    if (strlen(text) != file.len || !str_eq(utf8_clean(a, file.ptr, file.len), text)) {
        return fail(err, "%s: stream did not contain valid UTF-8", path);
    }
    const char *file_name = path_name(path), *dot = strrchr(file_name, '.');
    size_t stem = dot && dot > file_name ? (size_t)(dot - file_name) : strlen(file_name);
    const char *fallback_name = profile_file_name(a, str_dupn(a, file_name, stem));
    return profile_parse(a, text, fallback_name, out, err) && profile_save(a, out, err);
}

// ---------------------------------------------------------------- monitors

static bool is_core_code(u8 code) {
    return code == VCP_MODE || code == VCP_BRIGHTNESS || code == VCP_CONTRAST || code == VCP_COLOR_TEMP || code == VCP_RED_GAIN
        || code == VCP_GREEN_GAIN || code == VCP_BLUE_GAIN;
}

// 0xFC holds the key locks: a profile must never lock the joystick when applied.
static bool is_saved(Monitor *m, const Feature *f) {
    bool is_setting = f->kind != KIND_ACTION && f->kind != KIND_INFO && !f->force;
    return is_setting && f->code != VCP_SYSTEM_SWITCHES && !monitor_is_blocked(m, f->code);
}

bool profile_capture(Arena *a, Monitor *m, const char *name, Profile *out, Err *err) {
    const Feature *features[MAX_FEATURES], *saved[MAX_FEATURES];
    size_t feature_count = monitor_features(m, false, features), saved_count = 0;
    bool wanted[256] = {0};
    for (size_t i = 0; i < feature_count; i++) {
        if (!is_saved(m, features[i])) continue;
        saved[saved_count++] = features[i];
        wanted[features[i]->code] = true;
    }
    u8 mode_code = m->line == LINE_PROART ? VCP_PROART_PRESET : VCP_MODE;
    for (int code = 0; code < 256; code++) if (is_core_code((u8)code) && code != VCP_MODE) wanted[code] = true;
    if (m->is_asus || monitor_speaks_asus(m)) wanted[mode_code] = true;

    CodeValues values = {0}, asus = {0};
    bool failed = false;
    for (int code = 0; code < 256; code++) {
        Vcp vcp;
        if (!wanted[code]) continue;
        if (!monitor_get(m, (u8)code, &vcp, err)) { failed = true; continue; }
        bool known = false, locked = false;
        for (size_t i = 0; i < saved_count; i++) {
            if (saved[i]->code != code) continue;
            known = true;
            locked |= is_locked(saved[i], vcp);
        }
        if (!known) locked = code != VCP_TOGGLES && vcp.current == 0xFE && vcp.max == 0xFE;
        if (locked) continue;
        u16 value = code == VCP_TOGGLES ? vcp.current & ~PIXEL_CLEANING_BIT : vcp.current;
        put_code(&values, (u8)code, value);
        if (is_core_code((u8)code) || code == mode_code) put_code(&asus, (u8)code, value);
    }
    *out = (Profile){.name = str_dup(a, name), .model = str_dup(a, m->model)};
    out->values = list_codes(a, &values, &out->value_count);
    out->asus = list_codes(a, &asus, &out->asus_count);
    return out->value_count || !failed;
}

int profile_apply(Monitor *m, const Profile *p, Err *err) {
    VcpSet values = {0};
    for (size_t i = 0; i < p->value_count; i++) {
        int code = parse_code(p->values[i].key);
        if (code >= 0) set_put(&values, (u8)code, (u16)p->values[i].value);
    }
    return monitor_apply(m, &values, true, err);
}
