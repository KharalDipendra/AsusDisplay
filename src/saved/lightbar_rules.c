#include "lightbar_rules.h"
#include "base/config.h"
#include "base/fields.h"

static const char FILE_NAME[] = "lightbar_auto.json";

// A slot that ends before it starts runs over midnight. One that ends when it starts never runs.
bool slot_contains(const LightbarSlot *s, int minute_of_day) {
    if (minute_of_day < 0 || minute_of_day >= 24 * 60) return false;
    int start = MIN(s->start_hour, 23) * 60 + MIN(s->start_minute, 59);
    int end = MIN(s->end_hour, 23) * 60 + MIN(s->end_minute, 59);
    bool after_start = minute_of_day >= start, before_end = minute_of_day < end;
    return start <= end ? after_start && before_end : after_start || before_end;
}

const LightbarSlot *lightbar_active_slot(const LightbarConfig *config, int hour, int minute) {
    if (config->mode != BAR_AUTO_SCHEDULE || hour < 0 || hour >= 24 || minute < 0 || minute >= 60)
        return NULL;
    for (size_t i = 0; i < config->slot_count; i++) {
        if (config->slots[i].enabled && slot_contains(&config->slots[i], hour * 60 + minute))
            return &config->slots[i];
    }
    return NULL;
}

// ---- the file

// As written in the file.
static const char *const MODES[] = {
    [BAR_AUTO_NONE] = "none",
    [BAR_AUTO_APPS] = "app-sync",
    [BAR_AUTO_SCHEDULE] = "schedule",
};
static const char *const AUTO_OFF[] = {
    [BAR_OFF_NONE] = "none",
    [BAR_OFF_WITH_SCREEN] = "follow-screen-off",
    [BAR_OFF_WITH_SUSPEND] = "follow-suspend",
};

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
    Fields f = fields_of(load_json(a, FILE_NAME));
    LightbarConfig c = {
        .mode = (LightbarAuto)field_choice(&f, "mode", MODES, COUNT(MODES)),
        .auto_off = (LightbarAutoOff)field_choice(&f, "auto_off", AUTO_OFF, COUNT(AUTO_OFF)),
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
    json_set(j, "mode", json_new_str(&t, MODES[c->mode]));
    json_set(j, "auto_off", json_new_str(&t, AUTO_OFF[c->auto_off]));
    json_set(j, "app_rules", rules);
    json_set(j, "schedule_slots", slots);
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}
