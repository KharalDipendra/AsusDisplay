// The schedule and the rules for programs: which one is in effect now, and applying it once to the
// monitors that it means.
#include "autopilot.h"
#include "change.h"
#include "base/clock.h"
#include "base/text.h"
#include "saved/battery_options.h"
#include <string.h>

// ---- telling the app

static void publish_schedule(const Autopilot *p, const ScheduleEntry *active) {
    Event e = {.kind = EVENT_SCHEDULE};
    e.schedule.schedule = schedule_copy(&e.arena, &p->schedule.rules);
    if (active) {
        e.schedule.active = str_fmt(&e.arena, "%s (%02d:%02d)", active->name, active->hour,
                                    active->minute);
    }
    event_send(e);
}

static void publish_program_rules(const Autopilot *p, const ProgramRule *active) {
    Event e = {.kind = EVENT_PROGRAM_RULES};
    e.program_rules.rules = program_rules_copy(&e.arena, &p->programs.rules);
    e.program_rules.active = active ? str_dup(&e.arena, active->name) : NULL;
    event_send(e);
}

static void publish_battery_options(const Autopilot *p) {
    event_send((Event){.kind = EVENT_BATTERY_OPTIONS, .battery_options = p->battery.options});
}

// ---- opening and closing

void autopilot_open(Autopilot *p, Desk *d) {
    *p = (Autopilot){.desk = d};
    p->idle.watch = idle_watch_start(&p->arena);
    p->programs.rules = program_rules_load(&p->programs.arena);
    p->schedule.rules = schedule_load(&p->schedule.arena);
    p->battery.options = battery_options_load();
    publish_program_rules(p, NULL);
    publish_schedule(p, NULL);
    publish_battery_options(p);
}

void autopilot_close(Autopilot *p) {
    autopilot_undim(p);
    idle_watch_stop(p->idle.watch);
    arena_release(&p->schedule.arena);
    arena_release(&p->programs.arena);
    arena_release(&p->arena);
    *p = (Autopilot){0};
}

AutopilotNote *autopilot_note(Autopilot *p, MonitorHandle handle) {
    size_t needed = (size_t)handle + 1;
    if (needed > p->note_count) {
        AutopilotNote *notes = NEW_ARRAY(&p->arena, AutopilotNote, needed);
        if (p->note_count) memcpy(notes, p->notes, p->note_count * sizeof *notes);
        for (size_t i = p->note_count; i < needed; i++)
            notes[i] = (AutopilotNote){.degrees = -1, .battery = BATTERY_UNTOUCHED};
        p->notes = notes;
        p->note_count = needed;
    }
    return &p->notes[handle];
}

// ---- applying a rule

// The monitors that a rule is for.
typedef struct {
    MonitorHandle *at;
    size_t count;
} Targets;

// What a rule wants of them: a profile, or one value. Nothing when that is negative.
typedef struct {
    const char *profile;
    SettingId setting;
    i32 value;
} Wish;

static u64 targets_mask(Targets targets) {
    u64 mask = 0;
    for (size_t i = 0; i < targets.count; i++)
        if (targets.at[i] < 64) mask |= 1ull << targets.at[i];
    return mask;
}

enum { MOST_REFUSALS = 5, RETRY_MS = 2000 };

// Notes that this rule is in effect on these monitors. False when it was before. `rule` is NULL
// when none fits. `where` gets those on which it was not: when a monitor comes or goes, the others
// keep what the user has changed since.
static bool is_new(Applied *last, const char *rule, Targets targets, u64 *where) {
    Applied now = {.is_set = true, .has_rule = rule, .monitors = targets_mask(targets)};
    if (rule) copy_text(now.rule, sizeof now.rule, rule);
    bool same_rule = last->is_set && last->has_rule == now.has_rule && str_eq(last->rule, now.rule);
    *where = now.monitors;
    if (same_rule) {
        if (last->monitors == now.monitors) return false;
        *where &= ~last->monitors;
        if (last->refusals < MOST_REFUSALS) now.missing = last->missing & now.monitors;
    }
    *last = now;
    return true;
}

static bool is_applied(const Applied *last, const char *rule) {
    char noted[sizeof last->rule];
    copy_text(noted, sizeof noted, rule);
    return last->has_rule && str_eq(last->rule, noted);
}

// Kept, so that the app does not ask about a change that nobody made by hand.
static bool apply_to(Desk *d, MonitorHandle handle, Targets targets, Wish wish, Attempt attempt) {
    if (wish.profile) return change_apply_profile(d, handle, wish.profile, true, attempt);
    Edit edit = {.id = wish.setting, .kind = EDIT_SET, .amount = wish.value};
    // A rule for several names all of a model, so each gets it once without being copied to.
    if (targets.count > 1) return change_carry_out_alone(d, handle, edit, attempt);
    return change_carry_out(d, handle, edit, attempt);
}

// The monitors are bright only while they are written to when nobody is there.
static void apply(Autopilot *p, Applied *to, Targets targets, u64 where, Wish wish) {
    if (!where || (!wish.profile && wish.value < 0)) return;
    autopilot_undim(p);
    for (MonitorHandle h = 0; h < 64; h++)
        if (where >> h & 1 && !apply_to(p->desk, h, targets, wish, FIRST_TRY))
            to->missing |= 1ull << h;
    to->retry_at = now_ms() + RETRY_MS;
    autopilot_follow_idle(p);
}

static void apply_to_missing(Autopilot *p, Applied *to, Targets targets, Wish wish) {
    if (!to->missing || to->refusals >= MOST_REFUSALS || now_ms() < to->retry_at) return;
    bool was_refused = false;
    for (MonitorHandle h = 0; h < 64; h++) {
        if (!(to->missing >> h & 1) || !desk_answers(p->desk, h)) continue;
        autopilot_undim(p);
        if (apply_to(p->desk, h, targets, wish, RETRY))
            to->missing &= ~(1ull << h);
        else
            was_refused = true;
    }
    to->refusals += was_refused;
    to->retry_at = now_ms() + RETRY_MS;
    autopilot_follow_idle(p);
}

// ---- the schedule

bool autopilot_needs_schedule(const Autopilot *p) {
    return p->schedule.rules.enabled && p->desk->found_count;
}

void autopilot_follow_schedule(Autopilot *p) {
    if (!autopilot_needs_schedule(p)) return;
    const Schedule *rules = &p->schedule.rules;
    LocalTime now = local_time();
    const ScheduleEntry *entry = schedule_active(rules, now.hour, now.minute);
    Arena t = {0};
    Targets targets = {0};
    const char *model = rules->monitor ? rules->monitor : "all";
    targets.count = desk_meant(p->desk, model, &t, &targets.at);
    Applied *applied = &p->schedule.applied;
    Wish wish = {.value = -1};
    if (entry) wish = (Wish){entry->profile, SETTING_BRIGHTNESS, entry->brightness};
    u64 where;
    if (is_new(applied, entry ? entry->id : NULL, targets, &where)) {
        apply(p, applied, targets, where, wish);
        publish_schedule(p, entry);
    } else {
        apply_to_missing(p, applied, targets, wish);
    }
    arena_release(&t);
}

static const ScheduleEntry *schedule_in_effect(const Autopilot *p) {
    const Schedule *rules = &p->schedule.rules;
    for (size_t i = 0; i < rules->count; i++)
        if (is_applied(&p->schedule.applied, rules->at[i].id)) return &rules->at[i];
    return NULL;
}

// ---- rules for programs

bool autopilot_needs_programs(const Autopilot *p) {
    return p->programs.rules.enabled && p->desk->found_count;
}

// Leaves only the monitor that the window is on.
static void drop_others(const Desk *d, Targets *targets, const char *display) {
    size_t kept = 0;
    for (size_t i = 0; i < targets->count; i++) {
        const Monitor *m = desk_monitor(d, targets->at[i]);
        if (m && same_display(m->id, display)) targets->at[kept++] = targets->at[i];
    }
    targets->count = kept;
}

void autopilot_follow_programs(Autopilot *p, const RunningApps *running) {
    if (!autopilot_needs_programs(p)) return;
    const ProgramRules *rules = &p->programs.rules;
    const ProgramRule *rule = program_rules_match(rules, running->foreground, &running->processes);
    Arena t = {0};
    Targets targets = {0};
    const char *model = rule && rule->monitor ? rule->monitor : rules->monitor;
    targets.count = desk_meant(p->desk, model, &t, &targets.at);
    if (rules->only_when_on_monitor && running->monitor)
        drop_others(p->desk, &targets, running->monitor);
    Applied *applied = &p->programs.applied;
    Wish wish = {.setting = SETTING_MODE, .value = rules->default_mode};
    if (rule) wish = (Wish){rule->profile, SETTING_MODE, rule->mode};
    u64 where;
    if (is_new(applied, rule ? rule->id : NULL, targets, &where)) {
        apply(p, applied, targets, where, wish);
        publish_program_rules(p, rule);
    } else {
        apply_to_missing(p, applied, targets, wish);
    }
    arena_release(&t);
}

static const ProgramRule *program_rule_in_effect(const Autopilot *p) {
    const ProgramRules *rules = &p->programs.rules;
    for (size_t i = 0; i < rules->count; i++)
        if (is_applied(&p->programs.applied, rules->at[i].id)) return &rules->at[i];
    return NULL;
}

// ---- requests

// The app shows new rules before they are saved. When that fails it has to hear which ones are in
// use still.
static bool was_saved(bool ok, const char *what, const Err *err) {
    if (!ok) event_message(true, "Couldn't save %s: %s", what, err->msg);
    return ok;
}

void autopilot_set_schedule(Autopilot *p, const Request *r) {
    Err err;
    if (!was_saved(schedule_save(&r->schedule, &err), "schedule", &err)) {
        publish_schedule(p, schedule_in_effect(p));
        return;
    }
    arena_reset(&p->schedule.arena);
    p->schedule.rules = schedule_copy(&p->schedule.arena, &r->schedule);
    p->schedule.applied = (Applied){0};
    publish_schedule(p, NULL);
    autopilot_follow_schedule(p);
}

void autopilot_set_program_rules(Autopilot *p, const Request *r) {
    Err err;
    if (!was_saved(program_rules_save(&r->program_rules, &err), "app rules", &err)) {
        publish_program_rules(p, program_rule_in_effect(p));
        return;
    }
    arena_reset(&p->programs.arena);
    p->programs.rules = program_rules_copy(&p->programs.arena, &r->program_rules);
    p->programs.applied = (Applied){0};
    publish_program_rules(p, NULL);
}

void autopilot_set_battery_options(Autopilot *p, const Request *r) {
    Err err;
    if (!was_saved(battery_options_save(&r->battery_options, &err), "ZenScreen settings", &err)) {
        publish_battery_options(p);
        return;
    }
    p->battery.options = r->battery_options;
    p->battery.was_changed = true;
    publish_battery_options(p);
    autopilot_care_for_batteries(p);
}

void autopilot_preferences_changed(Autopilot *p, const Preferences *before) {
    const Preferences *now = p->desk->preferences;
    if (!now->idle_dim_minutes) autopilot_undim(p);
    if (now->auto_rotate == before->auto_rotate) return;
    for (size_t i = 0; i < p->note_count; i++)
        p->notes[i].degrees = -1;
}
