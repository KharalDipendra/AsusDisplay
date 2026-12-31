#include "lightbar_presets.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"
#include <string.h>

static const char FILE_NAME[] = "lightbar_presets.json";

LightbarPresets lightbar_default_presets(Arena *a) {
    static const LightbarPreset DEFAULTS[] = {
        {"Reading", {.front_on = true, .brightness = 80, .kelvin = 4500, .effect = EFFECT_STATIC}},
        {"Gaming",
         {.front_on = true,
          .brightness = 60,
          .kelvin = 5500,
          .rgb_on = true,
          .effect = EFFECT_CYCLE,
          .r = 235,
          .g = 111,
          .b = 146}},
        {"Night",
         {.front_on = true,
          .brightness = 30,
          .kelvin = 3000,
          .rgb_on = true,
          .effect = EFFECT_STATIC,
          .r = 196,
          .g = 167,
          .b = 231}},
        {"Movie",
         {.front_on = true,
          .brightness = 40,
          .kelvin = 3500,
          .rgb_on = true,
          .effect = EFFECT_BREATH,
          .r = 49,
          .g = 116,
          .b = 143}},
        {"Music",
         {.brightness = 50,
          .kelvin = 4500,
          .rgb_on = true,
          .effect = EFFECT_RAINBOW,
          .r = 156,
          .g = 207,
          .b = 216}},
        {"User 1",
         {.front_on = true,
          .brightness = 70,
          .kelvin = 4600,
          .effect = EFFECT_STATIC,
          .r = 255,
          .g = 255,
          .b = 255}},
        {"User 2",
         {.front_on = true,
          .brightness = 70,
          .kelvin = 5000,
          .rgb_on = true,
          .effect = EFFECT_STATIC,
          .r = 246,
          .g = 193,
          .b = 119}},
    };
    LightbarPresets p = {NEW_ARRAY(a, LightbarPreset, COUNT(DEFAULTS)), COUNT(DEFAULTS)};
    memcpy(p.at, DEFAULTS, sizeof DEFAULTS);
    return p;
}

// ---- the file

Json *lightbar_preset_json(Arena *a, const LightbarPreset *preset) {
    Json *j = json_object(a);
    json_set(j, "name", json_new_str(a, preset->name));
    zones_to_json(a, j, &preset->zones);
    return j;
}
static bool read_preset(const Json *j, LightbarPreset *out) {
    Fields f = fields_of(j);
    out->name = field_str(&f, "name");
    out->zones = zones_from_fields(&f);
    return f.ok;
}

static bool read_presets(Arena *a, const Json *list, LightbarPresets *out) {
    if (!json_is(list, JSON_ARRAY)) return false;
    *out = (LightbarPresets){.at = NEW_ARRAY(a, LightbarPreset, list->count)};
    JSON_EACH (item, list)
        if (!read_preset(item, &out->at[out->count++])) return false;
    return true;
}

static Json *presets_json(Arena *a, const LightbarPresets *p) {
    Json *list = json_array(a);
    for (size_t i = 0; i < p->count; i++)
        json_add(list, lightbar_preset_json(a, &p->at[i]));
    return list;
}

// The whole file, serial number to presets. Empty when any preset in it is damaged.
static Json *read_presets_file(Arena *a) {
    const Json *file = load_json(a, FILE_NAME);
    Json *clean = json_object(a);
    if (!json_is(file, JSON_OBJECT)) return clean;
    JSON_EACH (item, file) {
        LightbarPresets p;
        if (!read_presets(a, item, &p)) return json_object(a);
        json_set(clean, item->key, presets_json(a, &p));
    }
    return clean;
}

static const char *presets_key(const char *serial) {
    return is_blank(serial) ? "default" : serial;
}

LightbarPresets lightbar_presets_load(Arena *a, const char *serial) {
    LightbarPresets p;
    const Json *saved = json_get(read_presets_file(a), presets_key(serial));
    if (read_presets(a, saved, &p) && p.count) return p;
    return lightbar_default_presets(a);
}

bool lightbar_presets_save(const char *serial, const LightbarPresets *presets, Err *err) {
    Arena t = {0};
    Json *file = read_presets_file(&t);
    json_set(file, presets_key(serial), presets_json(&t, presets));
    json_sort(file);
    bool ok = save_json(FILE_NAME, file, err);
    arena_release(&t);
    return ok;
}
