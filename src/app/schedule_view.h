// Brightness and profiles by time of day, as the person sets it up. Every change is sent to the
// service, which saves the whole plan and acts on it.
#pragma once
#include "notice.h"
#include "service/channel.h"
#include "target.h"

typedef struct {
    Schedule plan;
    // The entry in effect, "Night (22:00)", or NULL.
    const char *active;
    // How it was before the last removal, for "Undo".
    Schedule before;
    // Answers from before the newest plan are old.
    u32 request;
    Arena arena, before_arena;
} ScheduleView;

void schedule_take(ScheduleView *v, Event *e);
void schedule_release(ScheduleView *v);

void schedule_enable(ScheduleView *v, bool on);
// A model, or NULL for all.
void schedule_set_monitor(ScheduleView *v, const char *model);
// Replaces the entry of that time. An error when `target` is NULL or a picture mode.
Notice schedule_add(ScheduleView *v, u8 hour, u8 minute, const Target *target);
void schedule_enable_entry(ScheduleView *v, size_t entry, bool on);
Notice schedule_remove(ScheduleView *v, size_t entry);
Notice schedule_restore(ScheduleView *v);
