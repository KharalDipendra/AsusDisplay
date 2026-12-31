#include "schedule.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"
#include <string.h>

static const char FILE_NAME[] = "schedule.json";

// ---- settings file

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
    s.entries = NEW_ARRAY(a, ScheduleEntry, entries->count);
    JSON_EACH (entry, entries)
        if (!read_entry(entry, &s.entries[s.count++])) return (Schedule){0};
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
        json_add(entries, entry_json(&t, &s->entries[i]));
    json_set(j, "enabled", json_new_bool(&t, s->enabled));
    json_set(j, "target_monitor", json_new_str(&t, s->monitor));
    json_set(j, "entries", entries);
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}

// ---- time of day

// Digits with white space around them, below `limit`. `end` is where the text must stop.
static bool parse_part(const char *s, const char *end, int limit, u8 *out) {
    while (s < end && is_space((u8)*s))
        s++;
    while (end > s && is_space((u8)end[-1]))
        end--;
    if (s == end) return false;
    int value = 0;
    for (; s < end; s++) {
        if (!is_digit((u8)*s)) return false;
        value = value * 10 + (*s - '0');
        if (value >= limit) return false;
    }
    *out = (u8)value;
    return true;
}

bool parse_time(const char *text, u8 *hour, u8 *minute) {
    const char *colon = strchr(text, ':');
    return colon && parse_part(text, colon, 24, hour)
           && parse_part(colon + 1, colon + strlen(colon), 60, minute);
}

const ScheduleEntry *schedule_active(const Schedule *s, int hour, int minute) {
    if (!s->enabled) return NULL;
    int now = CLAMP(hour, 0, 23) * 60 + CLAMP(minute, 0, 59), best_past = -1, best_any = -1;
    const ScheduleEntry *past = NULL,
                        *any = NULL; // the latest one before now, else yesterday's last
    for (const ScheduleEntry *e = s->entries; e < s->entries + s->count; e++) {
        if (!e->enabled) continue;
        int at = MIN(e->hour, 23) * 60 + MIN(e->minute, 59);
        if (at >= best_any) {
            best_any = at;
            any = e;
        }
        if (at <= now && at >= best_past) {
            best_past = at;
            past = e;
        }
    }
    return past ? past : any;
}
