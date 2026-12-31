#include "preferences.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"
#include "monitor/monitor.h"

static const char FILE_NAME[] = "settings.json";

Preferences preferences_defaults(void) {
    return (Preferences){
        .sleep_multiplier = 1.0,
        .idle_dim_level = 5,
        .theme = THEME_ROSE_PINE,
        .text_rendering = TEXT_GRAYSCALE,
        .language = LANGUAGE_EN,
        .program_poll_ms = 2000,
        .auto_check_updates = true,
    };
}

// ---- reading. Each of these leaves a value alone that the file does not have

static void read_bool(Fields *f, const char *key, bool *value) {
    *value = field_bool_or(f, key, *value);
}
static void read_u16(Fields *f, const char *key, u16 *value) {
    *value = (u16)field_int_or(f, key, 0, UINT16_MAX, *value);
}
static void read_multiplier(Fields *f, double *value) {
    const Json *saved = json_get(f->object, "sleep_multiplier");
    if (!saved) return;
    if (!json_is(saved, JSON_INT) && !json_is(saved, JSON_DOUBLE)) f->ok = false;
    *value = sane_sleep_multiplier(json_double(saved, *value));
}
static void read_poll_ms(Fields *f, u32 *value) {
    i64 ms = field_int_or(f, "appsync_poll_ms", 0, INT64_MAX, *value);
    *value = (u32)CLAMP(ms, PROGRAM_POLL_MIN_MS, PROGRAM_POLL_MAX_MS);
}
static void read_theme(Fields *f, Theme *value) {
    if (!json_get(f->object, "theme")) return;
    if (!theme_from_id(field_str(f, "theme"), value)) f->ok = false;
}
static void read_text_rendering(Fields *f, TextRendering *value) {
    if (!json_get(f->object, "text_rendering")) return;
    if (!text_rendering_from_id(field_str(f, "text_rendering"), value)) f->ok = false;
}
static void read_language(Fields *f, Language *value) {
    if (!json_get(f->object, "ui_language")) return;
    const char *id = field_str(f, "ui_language");
    // Older versions wrote "pt".
    if (str_eq(id, "pt")) id = "pt-pt";
    if (!language_from_id(id, value)) f->ok = false;
}

Preferences preferences_load(void) {
    Arena t = {0};
    Fields f = fields_of(load_json(&t, FILE_NAME));
    Preferences p = preferences_defaults();
    read_bool(&f, "sync_brightness", &p.sync_brightness);
    read_bool(&f, "mode_sync", &p.mode_sync);
    read_bool(&f, "auto_rotate", &p.auto_rotate);
    read_multiplier(&f, &p.sleep_multiplier);
    read_bool(&f, "hotkeys_enabled", &p.shortcuts_enabled);
    read_u16(&f, "idle_dim_minutes", &p.idle_dim_minutes);
    read_u16(&f, "idle_dim_level", &p.idle_dim_level);
    read_bool(&f, "target_mode", &p.target_mode);
    read_theme(&f, &p.theme);
    read_text_rendering(&f, &p.text_rendering);
    read_language(&f, &p.language);
    read_bool(&f, "sync_osd_language", &p.sync_osd_language);
    read_poll_ms(&f, &p.program_poll_ms);
    read_bool(&f, "auto_check_updates", &p.auto_check_updates);
    p.idle_dim_level = MIN(p.idle_dim_level, 100);
    arena_release(&t);
    return f.ok ? p : preferences_defaults();
}

// ---- writing

static Json *to_json(Arena *a, const Preferences *p) {
    Json *j = json_object(a);
    json_set(j, "sync_brightness", json_new_bool(a, p->sync_brightness));
    json_set(j, "mode_sync", json_new_bool(a, p->mode_sync));
    json_set(j, "auto_rotate", json_new_bool(a, p->auto_rotate));
    json_set(j, "sleep_multiplier", json_new_double(a, p->sleep_multiplier));
    json_set(j, "hotkeys_enabled", json_new_bool(a, p->shortcuts_enabled));
    json_set(j, "idle_dim_minutes", json_new_int(a, p->idle_dim_minutes));
    json_set(j, "idle_dim_level", json_new_int(a, p->idle_dim_level));
    json_set(j, "target_mode", json_new_bool(a, p->target_mode));
    json_set(j, "theme", json_new_str(a, theme_id(p->theme)));
    json_set(j, "text_rendering", json_new_str(a, text_rendering_id(p->text_rendering)));
    json_set(j, "ui_language", json_new_str(a, language_id(p->language)));
    json_set(j, "sync_osd_language", json_new_bool(a, p->sync_osd_language));
    json_set(j, "appsync_poll_ms", json_new_int(a, p->program_poll_ms));
    json_set(j, "auto_check_updates", json_new_bool(a, p->auto_check_updates));
    return j;
}

bool preferences_save(const Preferences *p, Err *err) {
    Arena t = {0};
    bool ok = save_json(FILE_NAME, to_json(&t, p), err);
    arena_release(&t);
    return ok;
}

// Compares the files, so that a preference can't be forgotten here and then never be saved.
bool preferences_are_same(const Preferences *a, const Preferences *b) {
    Arena t = {0};
    bool are_same = str_eq(json_text(&t, to_json(&t, a), false),
                           json_text(&t, to_json(&t, b), false));
    arena_release(&t);
    return are_same;
}
