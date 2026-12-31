// What happens by itself: rules for apps, the schedule, dimming when nobody is there, rotation,
// light bar and battery care.
#include "worker.h"
#include "base/clock.h"
#include "base/error.h"
#include "base/text.h"
#include <stdio.h>
#include <string.h>

// ---- what needs watching

static bool can_rotate(const Monitor *m) {
    return m->line == LINE_PORTABLE || m->line == LINE_PROART;
}

static bool any_can_rotate(const Worker *w) {
    for (size_t i = 0; i < w->monitor_count; i++)
        if (can_rotate(w->monitors[i].m)) return true;
    return false;
}
static bool any_portable(const Worker *w) {
    for (size_t i = 0; i < w->monitor_count; i++)
        if (w->monitors[i].m->line == LINE_PORTABLE) return true;
    return false;
}
static bool zenscreen_wanted(const Worker *w) {
    const ZenConfig *z = &w->zen;
    return z->battery_mode || z->optimized_charging || z->balanced_laptop_battery || z->stop_pd_out
           || w->zen_changed;
}
static bool bar_wanted(const Worker *w) {
    return w->bar_count
           && (w->bar_auto.mode != BAR_AUTO_NONE || w->bar_auto.auto_off == BAR_OFF_WITH_SCREEN);
}
bool worker_bar_needs_apps(const Worker *w) {
    return w->bar_count && w->bar_auto.mode == BAR_AUTO_APPS;
}

bool worker_timer_needed(const Worker *w, WorkerTimer t) {
    switch (t) {
    case TIMER_APPSYNC: return w->appsync.enabled && w->monitor_count;
    case TIMER_SCHEDULE: return w->schedule.enabled && w->monitor_count;
    case TIMER_IDLE: return w->settings.idle_dim_minutes || w->idle_dimmed;
#ifdef _WIN32
    case TIMER_DISPLAYS: return true; // no message arrives when only the driver restarts
#else
    case TIMER_DISPLAYS: return false;
#endif
    case TIMER_ROTATE: return w->settings.auto_rotate && any_can_rotate(w);
    case TIMER_BAR: return bar_wanted(w) || (zenscreen_wanted(w) && any_portable(w));
    case TIMER_PERIPHERALS: return !w->bar_count || !w->has_dial;
    case TIMER_UPDATE: return w->settings.auto_check_updates;
    case TIMER_COUNT: break;
    }
    return false;
}

// ---- rules and schedule

static u64 all_monitors(const Worker *w) {
    return w->monitor_count >= 64 ? ~0ull : (1ull << w->monitor_count) - 1;
}

// "all", a model name, or NULL for the usual ones. One bit for each monitor.
static u64 find_targets(const Worker *w, const char *selector, bool usually_all) {
    if (!w->monitor_count) return 0;
    if (str_eq(selector, "all") || (!selector && usually_all)) return all_monitors(w);
    if (!selector) return 1ull << MIN(w->active, w->monitor_count - 1);
    u64 targets = 0;
    for (size_t i = 0; i < w->monitor_count && i < 64; i++)
        if (str_eqi(w->monitors[i].m->model, selector)) targets |= 1ull << i;
    return targets;
}

// True when this rule was not applied to exactly these monitors yet. NULL stands for "no rule".
static bool is_new(Applied *last, const char *id, u64 targets) {
    Applied now = {.valid = true, .any_rule = id != NULL, .targets = targets};
    copy_text(now.id, sizeof now.id, id ? id : "");
    bool same = last->valid && last->any_rule == now.any_rule && last->targets == targets
                && str_eq(last->id, now.id);
    *last = now;
    return !same;
}

static void set_on_targets(Worker *w, u64 targets, const char *profile, const char *key,
                           i32 value) {
    if (!profile && value < 0) return;
    char number[16];
    snprintf(number, sizeof number, "%d", value);
    for (size_t i = 0; i < 64; i++) {
        if (!(targets >> i & 1)) continue;
        if (profile)
            worker_apply_profile(w, i, profile, true);
        else
            worker_write_and_keep(w, i, key, number, false);
    }
}

static void emit_schedule(Worker *w, const ScheduleEntry *active) {
    WorkerEvent e = {.kind = WE_SCHEDULE};
    Schedule *copy = e.data = NEW(&e.arena, Schedule);
    *copy = schedule_copy(&e.arena, &w->schedule);
    if (active)
        e.text = str_fmt(&e.arena, "%s (%02d:%02d)", active->name, active->hour, active->minute);
    worker_emit(w, e);
}

void worker_poll_schedule(Worker *w) {
    if (!w->schedule.enabled || !w->monitor_count) return;
    LocalTime now = local_time();
    const ScheduleEntry *entry = schedule_active(&w->schedule, now.hour, now.minute);
    u64 targets = find_targets(w, w->schedule.monitor, true);
    if (!is_new(&w->schedule_applied, entry ? entry->id : NULL, targets)) return;
    if (entry) set_on_targets(w, targets, entry->profile, "brightness", entry->brightness);
    emit_schedule(w, entry);
}

static void emit_appsync(Worker *w, const char *rule) {
    WorkerEvent e = {.kind = WE_APPSYNC};
    AppSync *copy = e.data = NEW(&e.arena, AppSync);
    *copy = appsync_copy(&e.arena, &w->appsync);
    e.text = str_dup(&e.arena, rule);
    worker_emit(w, e);
}

void worker_poll_appsync(Worker *w, const RunningApps *apps) {
    if (!w->appsync.enabled || !w->monitor_count) return;
    const AppRule *rule = appsync_match(&w->appsync, apps->foreground, &apps->processes);
    u64 targets = find_targets(w, rule && rule->monitor ? rule->monitor : w->appsync.monitor,
                               false);
    for (size_t i = 0;
         w->appsync.only_when_on_monitor && apps->monitor && i < w->monitor_count && i < 64; i++) {
        if (!same_display_id(w->monitors[i].m->id, apps->monitor)) targets &= ~(1ull << i);
    }
    if (!is_new(&w->appsync_applied, rule ? rule->id : NULL, targets)) return;
    if (rule)
        set_on_targets(w, targets, rule->profile, "mode", rule->mode);
    else
        set_on_targets(w, targets, NULL, "mode", w->appsync.default_mode);
    emit_appsync(w, rule ? rule->name : NULL);
}

// ---- dimming when nobody is there

static void emit_dimmed(Worker *w, bool on) {
    w->idle_dimmed = on;
    worker_emit(w, (WorkerEvent){.kind = WE_IDLE_DIM, .on = on});
}

void worker_undim(Worker *w) {
    if (!w->idle_dimmed) return;
    for (size_t i = 0; i < w->monitor_count; i++) {
        MonitorNote *note = w->monitors[i].note;
        if (!note->dimmed) continue;
        monitor_set(w->monitors[i].m, VCP_BRIGHTNESS, note->undimmed_brightness, NULL);
        worker_reload_feature(w, i, "brightness");
    }
    // Also for monitors that are gone: whoever plugs one in again looks after its brightness.
    for (MonitorNote *n = w->notes; n; n = n->next)
        n->dimmed = false;
    emit_dimmed(w, false);
}

static bool dim(Worker *w, size_t index) {
    Monitor *m = w->monitors[index].m;
    MonitorNote *note = w->monitors[index].note;
    u16 level = MIN(w->settings.idle_dim_level, 100);
    Vcp now;
    if (!monitor_get(m, VCP_BRIGHTNESS, &now, NULL) || now.current <= level) return false;
    if (!monitor_set(m, VCP_BRIGHTNESS, level, NULL)) return false;
    note->dimmed = true;
    note->undimmed_brightness = now.current;
    worker_reload_feature(w, index, "brightness");
    return true;
}

void worker_poll_idle(Worker *w) {
    u64 idle, limit = w->settings.idle_dim_minutes * 60000ull;
    if (!limit || !w->monitor_count) {
        worker_undim(w);
        return;
    }
    if (!idle_time_ms(w->idle, &idle)) return;
    if (idle < limit) {
        worker_undim(w);
    } else if (!w->idle_dimmed) {
        bool any = false;
        for (size_t i = 0; i < w->monitor_count; i++)
            any |= dim(w, i);
        if (any) emit_dimmed(w, true);
    }
}

// ---- rotation

void worker_poll_rotation(Worker *w) {
    if (!w->settings.auto_rotate) return;
    for (size_t i = 0; i < w->monitor_count; i++) {
        Monitor *m = w->monitors[i].m;
        Vcp value;
        if (!can_rotate(m) || !monitor_get(m, VCP_ORIENTATION, &value, NULL)) continue;
        int degrees = orientation_degrees(value.current);
        if (degrees < 0 || degrees == w->monitors[i].note->degrees) continue;
        w->monitors[i].note->degrees = degrees;
        if (os_rotate(m->id, m->connector, (u16)degrees, NULL))
            worker_message(w, false, "Auto-rotated display to %d°", degrees);
    }
}

// ---- light bar

static bool all_screens_off(Worker *w) {
    for (size_t i = 0; i < w->monitor_count; i++) {
        Vcp power;
        if (!monitor_get(w->monitors[i].m, VCP_POWER, &power, NULL)
            || (power.current != 4 && power.current != 5))
            return false;
    }
    return true;
}

static void follow_screen(Worker *w) {
    if (w->bar_auto.auto_off != BAR_OFF_WITH_SCREEN || !w->monitor_count) return;
    bool off = all_screens_off(w);
    if (off == w->bar_screen_off) return;
    w->bar_screen_off = off;
    for (size_t i = 0; off && i < w->bar_count; i++)
        lightbar_off(&w->bars[i], NULL);
    if (!off) worker_apply_bar_zones(w);
}

static bool rule_matches(const char *process, const RunningApps *apps) {
    Arena t = {0};
    char *name = str_trim(&t, process);
    while (str_ends(name, ".exe"))
        name[strlen(name) - 4] = 0;
    name = str_lower(&t, name);
    bool found = *name && apps->foreground && strstr(apps->foreground, name);
    for (size_t i = 0; *name && !found && i < apps->processes.len; i++)
        found = strstr(apps->processes.at[i], name) != NULL;
    arena_release(&t);
    return found;
}

static const char *preset_for_now(const Worker *w, const RunningApps *apps) {
    if (w->bar_auto.mode == BAR_AUTO_SCHEDULE) {
        LocalTime now = local_time();
        const LightbarSlot *slot = lightbar_active_slot(&w->bar_auto, now.hour, now.minute);
        return slot ? slot->preset : NULL;
    }
    for (size_t i = 0; w->bar_auto.mode == BAR_AUTO_APPS && i < w->bar_auto.rule_count; i++) {
        const LightbarAppRule *rule = &w->bar_auto.rules[i];
        if (rule->enabled && rule_matches(rule->process, apps)) return rule->preset;
    }
    return NULL;
}

void worker_poll_lightbar(Worker *w, const RunningApps *apps) {
    if (!w->bar_count) return;
    follow_screen(w);
    if (w->bar_screen_off) return;
    const char *preset = preset_for_now(w, apps);
    if (!preset || str_eq(preset, w->bar_last_auto)) return;
    copy_text(w->bar_last_auto, sizeof w->bar_last_auto, preset);
    worker_apply_bar_preset(w, preset);
}

// ---- battery care of portable monitors

static OptU16 read_optional(Monitor *m, u8 code) {
    Vcp value;
    return monitor_get(m, code, &value, NULL) ? SOME_U16(value.current) : (OptU16){0};
}

static void care_for_battery(Worker *w, Monitor *m, MonitorNote *note, HostPower host) {
    static const u8 CODES[] = {
        [ZEN_BRIGHTNESS] = VCP_BRIGHTNESS, [ZEN_PD_IN] = VCP_PD_IN, [ZEN_PD_OUT] = VCP_PD_OUT};
    OptU16 battery = read_optional(m, VCP_BATTERY), pd_in = read_optional(m, VCP_PD_IN),
           brightness = read_optional(m, VCP_BRIGHTNESS);
    if (battery.v > 100) battery = (OptU16){0};
    const Caps *caps = monitor_caps(m, NULL);
    size_t value_count = 0;
    const u16 *values = caps ? caps_values(caps, VCP_PD_IN, &value_count) : NULL;
    ZenAction actions[ZEN_MAX_ACTIONS];
    size_t count = zen_battery_step(&w->zen, &note->zen, battery, pd_in, values, value_count,
                                    brightness, host, actions);
    for (size_t i = 0; i < count; i++)
        monitor_set(m, CODES[actions[i].what], actions[i].value, NULL);
}

void worker_poll_zenscreen(Worker *w) {
    if (!zenscreen_wanted(w)) return;
    w->zen_changed = false;
    if (!any_portable(w)) return;
    HostPower host = host_power();
    for (size_t i = 0; i < w->monitor_count; i++) {
        if (w->monitors[i].m->line == LINE_PORTABLE)
            care_for_battery(w, w->monitors[i].m, w->monitors[i].note, host);
    }
}

// ---- commands

static bool saved(Worker *w, bool ok, const char *what, const Err *err) {
    if (!ok) worker_message(w, true, "Couldn't save %s: %s", what, err->msg);
    return ok;
}

static void set_appsync(Worker *w, const AppSync *c) {
    Err err;
    if (!saved(w, appsync_save(c, &err), "app rules", &err)) return;
    arena_reset(&w->appsync_arena);
    w->appsync = appsync_copy(&w->appsync_arena, c);
    w->appsync_applied.valid = false;
    emit_appsync(w, NULL);
}

static void set_schedule(Worker *w, const Schedule *s) {
    Err err;
    if (!saved(w, schedule_save(s, &err), "schedule", &err)) return;
    arena_reset(&w->schedule_arena);
    w->schedule = schedule_copy(&w->schedule_arena, s);
    w->schedule_applied.valid = false;
    emit_schedule(w, NULL);
    worker_poll_schedule(w);
}

static void emit_zenscreen(Worker *w) {
    WorkerEvent e = {.kind = WE_ZENSCREEN};
    ZenConfig *copy = e.data = NEW(&e.arena, ZenConfig);
    *copy = w->zen;
    worker_emit(w, e);
}

static void set_zenscreen(Worker *w, const ZenConfig *c) {
    Err err;
    if (!saved(w, zen_config_save(c, &err), "ZenScreen settings", &err)) return;
    w->zen = *c;
    w->zen_changed = true;
    emit_zenscreen(w);
    worker_poll_zenscreen(w);
}

static void set_bar_automation(Worker *w, const LightbarConfig *c) {
    Err err;
    if (!saved(w, lightbar_config_save(c, &err), "Light Bar automation", &err)) return;
    arena_reset(&w->bar_auto_arena);
    w->bar_auto = lightbar_config_copy(&w->bar_auto_arena, c);
    w->bar_last_auto[0] = 0;
    if (c->auto_off != BAR_OFF_WITH_SCREEN) w->bar_screen_off = false;
    worker_emit_lightbar(w, NULL);
}

static void list_installed_apps(Worker *w) {
    WorkerEvent e = {.kind = WE_INSTALLED_APPS};
    e.data = installed_apps(&e.arena, &e.count);
    worker_emit(w, e);
}

void worker_emit_automation(Worker *w) {
    emit_appsync(w, NULL);
    emit_schedule(w, NULL);
    emit_zenscreen(w);
}

void worker_automation_command(Worker *w, Command *c) {
    switch (c->kind) {
    case CMD_APPSYNC: set_appsync(w, c->data); break;
    case CMD_SCHEDULE: set_schedule(w, c->data); break;
    case CMD_ZENSCREEN: set_zenscreen(w, c->data); break;
    case CMD_BAR_AUTOMATION: set_bar_automation(w, c->data); break;
    case CMD_INSTALLED_APPS: list_installed_apps(w); break;
    default: break;
    }
}
