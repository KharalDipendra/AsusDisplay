#include "preferences.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"
#include "monitor/monitor.h"

static const char FILE_NAME[] = "settings.json";

Settings settings_defaults(void) {
    return (Settings){
        .sleep_multiplier = 1.0,
        .idle_dim_level = 5,
        .theme = THEME_ROSE_PINE,
        .text_rendering = TEXT_GRAYSCALE,
        .language = LANGUAGE_EN,
        .appsync_poll_ms = 2000,
        .auto_check_updates = true,
    };
}

static Theme read_theme(Fields *f, Theme theme) {
    if (json_get(f->object, "theme") && !theme_from_id(field_str(f, "theme"), &theme))
        f->ok = false;
    return theme;
}
static TextRendering read_text_rendering(Fields *f, TextRendering r) {
    if (json_get(f->object, "text_rendering")
        && !text_rendering_from_id(field_str(f, "text_rendering"), &r))
        f->ok = false;
    return r;
}
static Language read_language(Fields *f, Language l) {
    if (!json_get(f->object, "ui_language")) return l;
    const char *id = field_str(f, "ui_language");
    if (!language_from_id(str_eq(id, "pt") ? "pt-pt" : id, &l))
        f->ok = false; // "pt": from older versions
    return l;
}
static double read_multiplier(Fields *f, double fallback) {
    const Json *value = json_get(f->object, "sleep_multiplier");
    if (!value) return fallback;
    if (value->kind != JSON_INT && value->kind != JSON_DOUBLE) f->ok = false;
    return json_double(value, fallback);
}

Settings settings_load(void) {
    Arena t = {0};
    const Settings d = settings_defaults();
    Fields f = fields_of(load_json(&t, FILE_NAME));
    Settings s = {
        .sync_brightness = field_bool_or(&f, "sync_brightness", d.sync_brightness),
        .mode_sync = field_bool_or(&f, "mode_sync", d.mode_sync),
        .auto_rotate = field_bool_or(&f, "auto_rotate", d.auto_rotate),
        .sleep_multiplier = sane_sleep_multiplier(read_multiplier(&f, d.sleep_multiplier)),
        .hotkeys_enabled = field_bool_or(&f, "hotkeys_enabled", d.hotkeys_enabled),
        .idle_dim_minutes = (u16)field_int_or(&f, "idle_dim_minutes", 0, UINT16_MAX,
                                              d.idle_dim_minutes),
        .idle_dim_level = (u16)MIN(
            field_int_or(&f, "idle_dim_level", 0, UINT16_MAX, d.idle_dim_level), 100),
        .target_mode = field_bool_or(&f, "target_mode", d.target_mode),
        .theme = read_theme(&f, d.theme),
        .text_rendering = read_text_rendering(&f, d.text_rendering),
        .language = read_language(&f, d.language),
        .sync_osd_language = field_bool_or(&f, "sync_osd_language", d.sync_osd_language),
        .appsync_poll_ms = (u64)field_int_or(&f, "appsync_poll_ms", 0, INT64_MAX,
                                             (i64)d.appsync_poll_ms),
        .auto_check_updates = field_bool_or(&f, "auto_check_updates", d.auto_check_updates),
    };
    s.appsync_poll_ms = CLAMP(s.appsync_poll_ms, APPSYNC_POLL_MIN_MS, APPSYNC_POLL_MAX_MS);
    bool ok = f.ok;
    arena_release(&t);
    return ok ? s : d;
}

bool settings_save(const Settings *s, Err *err) {
    Arena t = {0};
    Json *j = json_object(&t);
    json_set(j, "sync_brightness", json_new_bool(&t, s->sync_brightness));
    json_set(j, "mode_sync", json_new_bool(&t, s->mode_sync));
    json_set(j, "auto_rotate", json_new_bool(&t, s->auto_rotate));
    json_set(j, "sleep_multiplier", json_new_double(&t, s->sleep_multiplier));
    json_set(j, "hotkeys_enabled", json_new_bool(&t, s->hotkeys_enabled));
    json_set(j, "idle_dim_minutes", json_new_int(&t, s->idle_dim_minutes));
    json_set(j, "idle_dim_level", json_new_int(&t, s->idle_dim_level));
    json_set(j, "target_mode", json_new_bool(&t, s->target_mode));
    json_set(j, "theme", json_new_str(&t, theme_id(s->theme)));
    json_set(j, "text_rendering", json_new_str(&t, text_rendering_id(s->text_rendering)));
    json_set(j, "ui_language", json_new_str(&t, language_id(s->language)));
    json_set(j, "sync_osd_language", json_new_bool(&t, s->sync_osd_language));
    json_set(j, "appsync_poll_ms", json_new_int(&t, (i64)s->appsync_poll_ms));
    json_set(j, "auto_check_updates", json_new_bool(&t, s->auto_check_updates));
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}
