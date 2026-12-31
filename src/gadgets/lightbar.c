#include "lightbar.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"
#include "base/utf8.h"
#include <math.h>
#include <string.h>

static const char PRESETS_FILE[] = "lightbar_presets.json", AUTO_FILE[] = "lightbar_auto.json";
enum {
    REPORT_ID = 0xEC,
    WHITE_MIN_K = 2700,
    WHITE_MAX_K = 6500,
    WHITE_RANGE_K = WHITE_MAX_K - WHITE_MIN_K
};

static const char *const EFFECT_NAMES[] = {"Static", "Breath", "Strobe", "Cycle",
                                           "Rainbow"}; // Effect - 1

const char *effect_name(Effect e) {
    return EFFECT_NAMES[e - EFFECT_STATIC];
}

static bool effect_known(int id) {
    return id >= EFFECT_STATIC && id <= EFFECT_RAINBOW;
}

bool effect_parse(const char *s, Effect *out) {
    static const struct {
        const char *word;
        Effect effect;
    } WORDS[] = {
        {"static", EFFECT_STATIC},     {"breath", EFFECT_BREATH},   {"breathing", EFFECT_BREATH},
        {"strobe", EFFECT_STROBE},     {"strobing", EFFECT_STROBE}, {"cycle", EFFECT_CYCLE},
        {"color-cycle", EFFECT_CYCLE}, {"rainbow", EFFECT_RAINBOW},
    };
    for (size_t i = 0; i < COUNT(WORDS); i++)
        if (str_is(s, WORDS[i].word)) return *out = WORDS[i].effect, true;
    return false;
}

LightbarZones lightbar_default_zones(void) {
    return (LightbarZones){
        .brightness = 70, .kelvin = 4600, .effect = EFFECT_STATIC, .r = 196, .g = 167, .b = 231};
}

// ---- white light

// The front light mixes a cool and a warm row of LEDs. Together they never get more than 70% of
// full power.
static const double MAX_POWER = 0.7;

void white_duty(u8 brightness, u16 kelvin, u8 *cool, u8 *warm) {
    int total = (int)round(MIN(brightness, 100) * MAX_POWER / 100.0 * 255.0);
    *cool = (u8)round((double)total * (CLAMP(kelvin, WHITE_MIN_K, WHITE_MAX_K) - WHITE_MIN_K)
                      / WHITE_RANGE_K);
    *warm = (u8)(total - *cool);
}

bool duty_to_white(u8 cool, u8 warm, u8 *brightness, u16 *kelvin) {
    int total = cool + warm;
    if (!total) {
        *brightness = 0;
        *kelvin = 4600;
        return false;
    }
    double percent = round(total * 100.0 / (MAX_POWER * 255.0));
    *brightness = (u8)CLAMP(percent, 1.0, 100.0);
    *kelvin = (u16)round(WHITE_MIN_K + (double)cool / total * WHITE_RANGE_K);
    return true;
}

// ---- reports

typedef enum { LIGHT_RGB = 0x00, LIGHT_FRONT = 0x01 } Light;

// The levels are red, green and blue, or cool and warm for the front light. What the other bytes
// mean is not known.
static bool send_light(Hid *h, Light light, Effect e, u8 level_1, u8 level_2, u8 level_3,
                       Err *err) {
    enum { SET_LIGHT = 0x35 };
    u8 report[LIGHTBAR_REPORT_LEN] = {
        REPORT_ID, SET_LIGHT, light, [5] = (u8)e, [8] = 0x01, [9] = level_1, level_2, level_3};
    return hid_write(h, report, sizeof report, err);
}
bool lightbar_set_white(Hid *h, u8 brightness, u16 kelvin, Err *err) {
    u8 cool, warm;
    white_duty(brightness, kelvin, &cool, &warm);
    return send_light(h, LIGHT_FRONT, EFFECT_STATIC, cool, warm, 0, err);
}
bool lightbar_front_off(Hid *h, Err *err) {
    return send_light(h, LIGHT_FRONT, EFFECT_STATIC, 0, 0, 0, err);
}
bool lightbar_set_rgb(Hid *h, Effect e, u8 r, u8 g, u8 b, Err *err) {
    return send_light(h, LIGHT_RGB, e, r, g, b, err);
}
bool lightbar_rgb_off(Hid *h, Err *err) {
    return lightbar_set_rgb(h, EFFECT_STATIC, 0, 0, 0, err);
}

bool lightbar_off(Hid *h, Err *err) {
    return lightbar_front_off(h, err) && lightbar_rgb_off(h, err);
}

bool lightbar_apply(Hid *h, const LightbarZones *z, Err *err) {
    bool front = z->front_on && z->brightness;
    if (!(front ? lightbar_set_white(h, z->brightness, z->kelvin, err)
                : lightbar_front_off(h, err)))
        return false;
    return z->rgb_on ? lightbar_set_rgb(h, z->effect, z->r, z->g, z->b, err)
                     : lightbar_rgb_off(h, err);
}

// ---- reading the device

size_t lightbar_find(Hid out[LIGHTBAR_MAX]) {
    static const HidFilter FILTER = {
        .vid = LIGHTBAR_VID, .pid = LIGHTBAR_PID, .min_output_len = LIGHTBAR_REPORT_LEN};
    return hid_find(&FILTER, out, LIGHTBAR_MAX);
}

// The device answers after it has seen the command twice, the second time with the top bit set.
static bool ask(Hid *h, u8 command, u8 part, u8 answer[LIGHTBAR_REPORT_LEN]) {
    u8 query[LIGHTBAR_REPORT_LEN] = {REPORT_ID, command, part};
    hid_flush(h);
    if (!hid_set_output(h, query, sizeof query, NULL)) return false;
    query[1] |= 0x80;
    return hid_set_output(h, query, sizeof query, NULL)
           && hid_read_exact(h, answer, LIGHTBAR_REPORT_LEN, 500, NULL);
}

static const char *ask_text(Hid *h, Arena *a, u8 command) {
    u8 answer[LIGHTBAR_REPORT_LEN];
    if (!ask(h, command, 0x00, answer)) return NULL;
    const char *text = str_trim(a, utf8_clean(a, answer + 2, sizeof answer - 2));
    return *text ? text : NULL;
}

void lightbar_state(Hid *h, Arena *a, LightbarState *out) {
    enum { FIRMWARE = 0x02, MODEL = 0x08, COLORS = 0x31, EFFECT = 0x32, OVERPOWER = 0x42 };
    u8 answer[LIGHTBAR_REPORT_LEN];
    LightbarZones z = lightbar_default_zones();
    *out = (LightbarState){.path = str_dup(a, h->path),
                           .serial = *h->serial ? str_dup(a, h->serial) : NULL};
    out->model = ask_text(h, a, MODEL);
    out->firmware = ask_text(h, a, FIRMWARE);
    out->overpower = ask(h, OVERPOWER, 0x01, answer) && answer[2];
    // Three bytes from 10 on hold the levels, and byte 6 the effect.
    if (ask(h, COLORS, LIGHT_FRONT, answer)) {
        u8 brightness;
        u16 kelvin;
        z.front_on = duty_to_white(answer[10], answer[11], &brightness, &kelvin);
        if (z.front_on) {
            z.brightness = brightness;
            z.kelvin = kelvin;
        }
    }
    if (ask(h, EFFECT, 0x00, answer)) {
        z.rgb_on = answer[6] != 0;
        if (z.rgb_on) z.effect = effect_known(answer[6]) ? (Effect)answer[6] : EFFECT_STATIC;
    }
    if (ask(h, COLORS, LIGHT_RGB, answer) && (answer[10] | answer[11] | answer[12])) {
        z.r = answer[10];
        z.g = answer[11];
        z.b = answer[12];
    }
    out->zones = z;
}

// ---- JSON

static void put_zones(Arena *a, Json *j, const LightbarZones *z) {
    json_set(j, "front_on", json_new_bool(a, z->front_on));
    json_set(j, "brightness", json_new_int(a, z->brightness));
    json_set(j, "kelvin", json_new_int(a, z->kelvin));
    json_set(j, "rgb_on", json_new_bool(a, z->rgb_on));
    json_set(j, "effect", json_new_str(a, effect_name(z->effect)));
    json_set(j, "r", json_new_int(a, z->r));
    json_set(j, "g", json_new_int(a, z->g));
    json_set(j, "b", json_new_int(a, z->b));
}

Json *lightbar_state_json(Arena *a, const LightbarState *s) {
    Json *j = json_object(a);
    json_set(j, "path", json_new_str(a, s->path));
    json_set(j, "serial", json_new_str(a, s->serial));
    json_set(j, "model", json_new_str(a, s->model));
    json_set(j, "firmware", json_new_str(a, s->firmware));
    json_set(j, "overpower", json_new_bool(a, s->overpower));
    put_zones(a, j, &s->zones);
    return j;
}

Json *lightbar_preset_json(Arena *a, const LightbarPreset *p) {
    Json *j = json_object(a);
    json_set(j, "name", json_new_str(a, p->name));
    put_zones(a, j, &p->zones);
    return j;
}

static bool read_preset(const Json *j, LightbarPreset *out) {
    Fields f = fields_of(j);
    out->name = field_str(&f, "name");
    out->zones = (LightbarZones){
        .front_on = field_bool(&f, "front_on"),
        .brightness = (u8)field_int(&f, "brightness", 0, UINT8_MAX),
        .kelvin = (u16)field_int(&f, "kelvin", 0, UINT16_MAX),
        .rgb_on = field_bool(&f, "rgb_on"),
        .effect = (Effect)(EFFECT_STATIC
                           + field_choice(&f, "effect", EFFECT_NAMES, COUNT(EFFECT_NAMES))),
        .r = (u8)field_int(&f, "r", 0, UINT8_MAX),
        .g = (u8)field_int(&f, "g", 0, UINT8_MAX),
        .b = (u8)field_int(&f, "b", 0, UINT8_MAX),
    };
    return f.ok;
}

// ---- presets, kept per light bar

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
    Json *file = load_json(a, PRESETS_FILE), *clean = json_object(a);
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
    bool found = read_presets(a, json_get(read_presets_file(a), presets_key(serial)), &p)
                 && p.count;
    return found ? p : lightbar_default_presets(a);
}

bool lightbar_presets_save(const char *serial, const LightbarPresets *p, Err *err) {
    Arena t = {0};
    Json *file = read_presets_file(&t);
    json_set(file, presets_key(serial), presets_json(&t, p));
    json_sort(file);
    bool ok = save_json(PRESETS_FILE, file, err);
    arena_release(&t);
    return ok;
}

// ---- automatic presets

static const char *const AUTO_NAMES[] = {"none", "app-sync", "schedule"}; // LightbarAuto
static const char *const AUTO_OFF_NAMES[] = {"none", "follow-screen-off",
                                             "follow-suspend"}; // LightbarAutoOff

static bool read_rule(const Json *j, LightbarAppRule *out) {
    Fields f = fields_of(j);
    *out = (LightbarAppRule){field_str(&f, "process_match"), field_str(&f, "preset_name"),
                             field_bool(&f, "enabled")};
    return f.ok;
}
static bool read_slot(const Json *j, LightbarSlot *out) {
    Fields f = fields_of(j);
    *out = (LightbarSlot){
        .start_hour = (u8)field_int(&f, "start_hour", 0, UINT8_MAX),
        .start_minute = (u8)field_int(&f, "start_min", 0, UINT8_MAX),
        .end_hour = (u8)field_int(&f, "end_hour", 0, UINT8_MAX),
        .end_minute = (u8)field_int(&f, "end_min", 0, UINT8_MAX),
        .preset = field_str(&f, "preset_name"),
        .enabled = field_bool(&f, "enabled"),
    };
    return f.ok;
}

LightbarConfig lightbar_config_load(Arena *a) {
    Fields f = fields_of(load_json(a, AUTO_FILE));
    LightbarConfig c = {
        .mode = (LightbarAuto)field_choice(&f, "mode", AUTO_NAMES, COUNT(AUTO_NAMES)),
        .auto_off = (LightbarAutoOff)field_choice(&f, "auto_off", AUTO_OFF_NAMES,
                                                  COUNT(AUTO_OFF_NAMES)),
    };
    const Json *rules = field_list_or_none(&f, "app_rules"),
               *slots = field_list_or_none(&f, "schedule_slots");
    if (!f.ok) return (LightbarConfig){0};
    c.rules = NEW_ARRAY(a, LightbarAppRule, rules ? rules->count : 0);
    c.slots = NEW_ARRAY(a, LightbarSlot, slots ? slots->count : 0);
    JSON_EACH (rule, rules)
        if (!read_rule(rule, &c.rules[c.rule_count++])) return (LightbarConfig){0};
    JSON_EACH (slot, slots)
        if (!read_slot(slot, &c.slots[c.slot_count++])) return (LightbarConfig){0};
    return c;
}

static Json *rule_json(Arena *a, const LightbarAppRule *r) {
    Json *j = json_object(a);
    json_set(j, "process_match", json_new_str(a, r->process));
    json_set(j, "preset_name", json_new_str(a, r->preset));
    json_set(j, "enabled", json_new_bool(a, r->enabled));
    return j;
}
static Json *slot_json(Arena *a, const LightbarSlot *s) {
    Json *j = json_object(a);
    json_set(j, "start_hour", json_new_int(a, s->start_hour));
    json_set(j, "start_min", json_new_int(a, s->start_minute));
    json_set(j, "end_hour", json_new_int(a, s->end_hour));
    json_set(j, "end_min", json_new_int(a, s->end_minute));
    json_set(j, "preset_name", json_new_str(a, s->preset));
    json_set(j, "enabled", json_new_bool(a, s->enabled));
    return j;
}

bool lightbar_config_save(const LightbarConfig *c, Err *err) {
    Arena t = {0};
    Json *rules = json_array(&t), *slots = json_array(&t), *j = json_object(&t);
    for (size_t i = 0; i < c->rule_count; i++)
        json_add(rules, rule_json(&t, &c->rules[i]));
    for (size_t i = 0; i < c->slot_count; i++)
        json_add(slots, slot_json(&t, &c->slots[i]));
    json_set(j, "mode", json_new_str(&t, AUTO_NAMES[c->mode]));
    json_set(j, "auto_off", json_new_str(&t, AUTO_OFF_NAMES[c->auto_off]));
    json_set(j, "app_rules", rules);
    json_set(j, "schedule_slots", slots);
    bool ok = save_json(AUTO_FILE, j, err);
    arena_release(&t);
    return ok;
}

// A slot that ends before it starts runs over midnight. One that ends when it starts never runs.
bool slot_contains(const LightbarSlot *s, int minute_of_day) {
    if (minute_of_day < 0 || minute_of_day >= 24 * 60) return false;
    int start = MIN(s->start_hour, 23) * 60 + MIN(s->start_minute, 59);
    int end = MIN(s->end_hour, 23) * 60 + MIN(s->end_minute, 59);
    bool after_start = minute_of_day >= start, before_end = minute_of_day < end;
    return start <= end ? after_start && before_end : after_start || before_end;
}

const LightbarSlot *lightbar_active_slot(const LightbarConfig *c, int hour, int minute) {
    if (c->mode != BAR_AUTO_SCHEDULE || hour < 0 || hour >= 24 || minute < 0 || minute >= 60)
        return NULL;
    for (size_t i = 0; i < c->slot_count; i++) {
        if (c->slots[i].enabled && slot_contains(&c->slots[i], hour * 60 + minute))
            return &c->slots[i];
    }
    return NULL;
}
