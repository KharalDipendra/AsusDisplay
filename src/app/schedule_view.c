#include "schedule_view.h"
#include "base/array.h"
#include "base/text.h"

void schedule_take(ScheduleView *v, Event *e) {
    if (e->answers < v->request) return;
    v->plan = e->schedule.schedule;
    v->active = e->schedule.active;
    arena_move(&v->arena, &e->arena);
}

void schedule_release(ScheduleView *v) {
    arena_release(&v->arena);
    arena_release(&v->before_arena);
}

static void send(ScheduleView *v) {
    Request r = {.kind = REQUEST_SCHEDULE};
    r.schedule = schedule_copy(&r.arena, &v->plan);
    v->request = request_send(r);
}

void schedule_enable(ScheduleView *v, bool on) {
    v->plan.enabled = on;
    send(v);
}

void schedule_set_monitor(ScheduleView *v, const char *model) {
    v->plan.monitor = str_dup(&v->arena, model);
    send(v);
}

// ---- entries

static int minute_of_day(const ScheduleEntry *e) {
    return e->hour * 60 + e->minute;
}

// The list is in order of time.
static size_t place_for(const Schedule *s, const ScheduleEntry *entry) {
    size_t place = 0;
    while (place < s->count && minute_of_day(&s->at[place]) < minute_of_day(entry))
        place++;
    return place;
}

static const char *new_id(Arena *arena, const Schedule *s, const ScheduleEntry *entry) {
    u64 highest = 0;
    for (size_t i = 0; i < s->count; i++)
        highest = MAX(highest, number_in_id(s->at[i].id));
    return str_fmt(arena, "sched-%02u%02u-%llu", entry->hour, entry->minute,
                   (unsigned long long)highest + 1);
}

Notice schedule_add(ScheduleView *v, u8 hour, u8 minute, const Target *target) {
    Schedule *s = &v->plan;
    Arena *arena = &v->arena;
    ScheduleEntry entry = {.hour = MIN(hour, 23),
                           .minute = MIN(minute, 59),
                           .brightness = KEEP_BRIGHTNESS,
                           .enabled = true};
    if (!target_store(arena, target, TARGET_BRIGHTNESS, &entry.profile, &entry.brightness))
        return notice_error("Pick a brightness level or saved profile");
    entry.name = entry.profile ? str_fmt(arena, "Profile %s", entry.profile)
                               : str_fmt(arena, "Brightness %d%%", entry.brightness);
    size_t place = place_for(s, &entry);
    bool is_taken = place < s->count && minute_of_day(&s->at[place]) == minute_of_day(&entry);
    if (is_taken) {
        entry.id = s->at[place].id;
    } else {
        entry.id = new_id(arena, s, &entry);
        s->at = array_with_gap(arena, s->at, s->count++, place, sizeof entry);
    }
    s->at[place] = entry;
    send(v);
    if (!is_taken) return (Notice){0};
    return notice_done("Updated %02u:%02u schedule", entry.hour, entry.minute);
}

void schedule_enable_entry(ScheduleView *v, size_t entry, bool on) {
    if (entry >= v->plan.count) return;
    v->plan.at[entry].enabled = on;
    send(v);
}

Notice schedule_remove(ScheduleView *v, size_t entry) {
    Schedule *s = &v->plan;
    if (entry >= s->count) return (Notice){0};
    const ScheduleEntry removed = s->at[entry];
    arena_reset(&v->before_arena);
    v->before = schedule_copy(&v->before_arena, s);
    array_remove(s->at, s->count--, entry, sizeof removed);
    send(v);
    return notice_with_undo(UNDO_SCHEDULE_ENTRY, "Removed schedule entry %02u:%02u", removed.hour,
                            removed.minute);
}

Notice schedule_restore(ScheduleView *v) {
    v->plan = schedule_copy(&v->arena, &v->before);
    send(v);
    return notice_done("Restored schedule");
}
