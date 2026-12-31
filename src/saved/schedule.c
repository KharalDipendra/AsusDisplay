#include "schedule.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"
#include <string.h>

static const char FILE_NAME[] = "schedule.json";

// ---- what is in effect now

static int minute_of_day(const ScheduleEntry *e) {
    return MIN(e->hour, 23) * 60 + MIN(e->minute, 59);
}

// The last enabled entry that starts no later than `latest`. Of two at the same time the later one
// in the list counts.
static const ScheduleEntry *last_entry_until(const Schedule *s, int latest) {
    const ScheduleEntry *best = NULL;
    for (const ScheduleEntry *e = s->at; e < s->at + s->count; e++) {
        if (!e->enabled || minute_of_day(e) > latest) continue;
        if (!best || minute_of_day(e) >= minute_of_day(best)) best = e;
    }
    return best;
}

const ScheduleEntry *schedule_active(const Schedule *s, int hour, int minute) {
    enum { MIDNIGHT = 24 * 60 };
    if (!s->enabled) return NULL;
    int now = CLAMP(hour, 0, 23) * 60 + CLAMP(minute, 0, 59);
    const ScheduleEntry *today = last_entry_until(s, now);
    return today ? today : last_entry_until(s, MIDNIGHT);
}

// ---- the file

static bool read_entry(const Json *j, ScheduleEntry *out) {
    Fields f = fields_of(j);
    *out = (ScheduleEntry){
        .id = field_str(&f, "id"),
        .name = field_str(&f, "name"),
        .hour = (u8)field_int(&f, "hour", 0, UINT8_MAX),
        .minute = (u8)field_int(&f, "minute", 0, UINT8_MAX),
        .brightness = field_optional_u16(&f, "target_brightness"),
        .profile = field_optional_str(&f, "target_profile"),
        .enabled = field_bool(&f, "enabled"),
    };
    return f.ok;
}

Schedule schedule_load(Arena *a) {
    Fields f = fields_of(load_json(a, FILE_NAME));
    Schedule s = {.enabled = field_bool(&f, "enabled"),
                  .monitor = field_optional_str(&f, "target_monitor")};
    const Json *entries = field_list(&f, "entries");
    if (!f.ok) return (Schedule){0};
    s.at = NEW_ARRAY(a, ScheduleEntry, entries->count);
    JSON_EACH (entry, entries)
        if (!read_entry(entry, &s.at[s.count++])) return (Schedule){0};
    return s;
}

static Json *entry_json(Arena *a, const ScheduleEntry *e) {
    Json *j = json_object(a);
    json_set(j, "id", json_new_str(a, e->id));
    json_set(j, "name", json_new_str(a, e->name));
    json_set(j, "hour", json_new_int(a, e->hour));
    json_set(j, "minute", json_new_int(a, e->minute));
    json_set(j, "target_brightness", json_optional_u16(a, e->brightness));
    json_set(j, "target_profile", json_new_str(a, e->profile));
    json_set(j, "enabled", json_new_bool(a, e->enabled));
    return j;
}

bool schedule_save(const Schedule *s, Err *err) {
    Arena t = {0};
    Json *entries = json_array(&t), *j = json_object(&t);
    for (size_t i = 0; i < s->count; i++)
        json_add(entries, entry_json(&t, &s->at[i]));
    json_set(j, "enabled", json_new_bool(&t, s->enabled));
    json_set(j, "target_monitor", json_new_str(&t, s->monitor));
    json_set(j, "entries", entries);
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}

Schedule schedule_copy(Arena *a, const Schedule *s) {
    Schedule copy = *s;
    copy.monitor = str_dup(a, s->monitor);
    copy.at = NEW_ARRAY(a, ScheduleEntry, s->count);
    for (size_t i = 0; i < s->count; i++) {
        ScheduleEntry *e = &copy.at[i];
        *e = s->at[i];
        e->id = str_dup(a, e->id);
        e->name = str_dup(a, e->name);
        e->profile = str_dup(a, e->profile);
    }
    return copy;
}
