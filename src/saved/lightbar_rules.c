#include "lightbar_rules.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"

static const char FILE_NAME[] = "lightbar_auto.json";

// ---- what is in effect now

bool slot_contains(const LightbarSlot *slot, int minute_of_day) {
    if (minute_of_day < 0 || minute_of_day >= 24 * 60) return false;
    int start = MIN(slot->start_hour, 23) * 60 + MIN(slot->start_minute, 59);
    int end = MIN(slot->end_hour, 23) * 60 + MIN(slot->end_minute, 59);
    bool has_started = minute_of_day >= start, has_not_ended = minute_of_day < end;
    bool is_over_midnight = end < start;
    return is_over_midnight ? has_started || has_not_ended : has_started && has_not_ended;
}

const LightbarSlot *lightbar_active_slot(const LightbarRules *rules, int hour, int minute) {
    if (rules->trigger != BAR_BY_TIME) return NULL;
    if (hour < 0 || hour >= 24 || minute < 0 || minute >= 60) return NULL;
    for (size_t i = 0; i < rules->slot_count; i++) {
        const LightbarSlot *slot = &rules->slots[i];
        if (slot->enabled && slot_contains(slot, hour * 60 + minute)) return slot;
    }
    return NULL;
}

// ---- the file

static const char *const TRIGGERS[] = {
    [BAR_BY_HAND] = "none",
    [BAR_BY_PROGRAM] = "app-sync",
    [BAR_BY_TIME] = "schedule",
};
static const char *const OFF[] = {
    [BAR_STAYS_ON] = "none",
    [BAR_OFF_WITH_SCREEN] = "follow-screen-off",
    [BAR_OFF_WITH_SUSPEND] = "follow-suspend",
};

static bool read_program(const Json *j, LightbarProgram *out) {
    Fields f = fields_of(j);
    *out = (LightbarProgram){
        .process = field_str(&f, "process_match"),
        .preset = field_str(&f, "preset_name"),
        .enabled = field_bool(&f, "enabled"),
    };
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

static bool read_programs(Arena *a, const Json *list, LightbarRules *out) {
    out->programs = NEW_ARRAY(a, LightbarProgram, list ? list->count : 0);
    JSON_EACH (item, list)
        if (!read_program(item, &out->programs[out->program_count++])) return false;
    return true;
}
static bool read_slots(Arena *a, const Json *list, LightbarRules *out) {
    out->slots = NEW_ARRAY(a, LightbarSlot, list ? list->count : 0);
    JSON_EACH (item, list)
        if (!read_slot(item, &out->slots[out->slot_count++])) return false;
    return true;
}

LightbarRules lightbar_rules_load(Arena *a) {
    Fields f = fields_of(load_json(a, FILE_NAME));
    LightbarRules rules = {
        .trigger = (LightbarTrigger)field_choice(&f, "mode", TRIGGERS, COUNT(TRIGGERS)),
        .off = (LightbarOff)field_choice(&f, "auto_off", OFF, COUNT(OFF)),
    };
    const Json *programs = field_list_or_none(&f, "app_rules");
    const Json *slots = field_list_or_none(&f, "schedule_slots");
    if (f.ok && read_programs(a, programs, &rules) && read_slots(a, slots, &rules)) return rules;
    return (LightbarRules){0};
}

static Json *program_json(Arena *a, const LightbarProgram *p) {
    Json *j = json_object(a);
    json_set(j, "process_match", json_new_str(a, p->process));
    json_set(j, "preset_name", json_new_str(a, p->preset));
    json_set(j, "enabled", json_new_bool(a, p->enabled));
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

bool lightbar_rules_save(const LightbarRules *rules, Err *err) {
    Arena t = {0};
    Json *programs = json_array(&t), *slots = json_array(&t), *j = json_object(&t);
    for (size_t i = 0; i < rules->program_count; i++)
        json_add(programs, program_json(&t, &rules->programs[i]));
    for (size_t i = 0; i < rules->slot_count; i++)
        json_add(slots, slot_json(&t, &rules->slots[i]));
    json_set(j, "mode", json_new_str(&t, TRIGGERS[rules->trigger]));
    json_set(j, "auto_off", json_new_str(&t, OFF[rules->off]));
    json_set(j, "app_rules", programs);
    json_set(j, "schedule_slots", slots);
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}

LightbarRules lightbar_rules_copy(Arena *a, const LightbarRules *rules) {
    LightbarRules copy = *rules;
    copy.programs = NEW_ARRAY(a, LightbarProgram, rules->program_count);
    copy.slots = NEW_ARRAY(a, LightbarSlot, rules->slot_count);
    for (size_t i = 0; i < rules->program_count; i++) {
        const LightbarProgram *p = &rules->programs[i];
        copy.programs[i] = (LightbarProgram){.process = str_dup(a, p->process),
                                             .preset = str_dup(a, p->preset),
                                             .enabled = p->enabled};
    }
    for (size_t i = 0; i < rules->slot_count; i++) {
        copy.slots[i] = rules->slots[i];
        copy.slots[i].preset = str_dup(a, rules->slots[i].preset);
    }
    return copy;
}
