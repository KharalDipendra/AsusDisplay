// The worker thread: takes commands one by one, and in between reads monitors, starts devices and
// runs what has a timer.
#include "worker.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/thread.h"
#include <stdio.h>

// ---- reporting back

void worker_emit(Worker *w, WorkerEvent e) {
    e.seq = w->seq;
    events_push(e);
}

void worker_message(Worker *w, bool is_error, const char *fmt, ...) {
    WorkerEvent e = {.kind = WE_MESSAGE, .on = is_error};
    Buf text = {.arena = &e.arena};
    va_list args;
    va_start(args, fmt);
    buf_vfmt(&text, fmt, args);
    va_end(args);
    e.text = buf_str(&text);
    worker_emit(w, e);
}

static void emit_profiles(Worker *w) {
    WorkerEvent e = {.kind = WE_PROFILES};
    Profiles *list = e.data = NEW(&e.arena, Profiles);
    *list = profiles_list(&e.arena);
    worker_emit(w, e);
}

// ---- state

static void worker_init(Worker *w, const Settings *s, bool all_vcp) {
    *w = (Worker){.settings = *s, .all_vcp = all_vcp, .last_pip_mode = 1, .osd_open_on = -1};
    w->settings.sleep_multiplier = sane_sleep_multiplier(s->sleep_multiplier);
    w->idle = idle_watch_start(&w->arena);
    w->appsync = appsync_load(&w->appsync_arena);
    w->schedule = schedule_load(&w->schedule_arena);
    w->zen = zen_config_load();
    w->bar.zones = lightbar_default_zones();
    w->presets = lightbar_presets_load(&w->bar_arena, NULL);
    w->bar_auto = lightbar_config_load(&w->bar_auto_arena);
}

static void worker_free(Worker *w) {
    if (w->monitor_count) monitors_close(w->found, w->monitor_count);
    for (size_t i = 0; i < w->bar_count; i++)
        hid_close(&w->bars[i]);
    if (w->has_dial) hid_close(&w->dial);
    idle_watch_stop(w->idle);
    Arena *arenas[] = {&w->arena,          &w->monitors_arena, &w->os_arena,      &w->appsync_arena,
                       &w->schedule_arena, &w->bar_arena,      &w->bar_auto_arena};
    for (size_t i = 0; i < COUNT(arenas); i++)
        arena_release(arenas[i]);
}

// The app sends all of its settings at once; what differs from before decides what has to be done.
static void use_settings(Worker *w, const Settings *new) {
    Settings old = w->settings;
    w->settings = *new;
    w->settings.sleep_multiplier = sane_sleep_multiplier(new->sleep_multiplier);
    if (old.auto_rotate != new->auto_rotate)
        for (MonitorNote *n = w->notes; n; n = n->next)
            n->degrees = -1;
    if (!new->idle_dim_minutes) worker_undim(w);
    if (old.sleep_multiplier != w->settings.sleep_multiplier) worker_discover(w, false);
}

// ---- commands

static void save_profile(Worker *w, size_t index, const char *name) {
    Monitor *m = worker_monitor(w, index);
    if (!m) return;
    Arena t = {0};
    Profile p;
    Err err;
    if (profile_capture(&t, m, name, &p, &err) && profile_save(&t, &p, &err)) {
        emit_profiles(w);
        worker_message(w, false, "Saved profile \"%s\"", name);
    } else {
        worker_message(w, true, "Couldn't save profile: %s", err.msg);
    }
    arena_release(&t);
}

static void delete_profile(Worker *w, const char *name) {
    Err err;
    if (profile_delete(name, &err))
        emit_profiles(w);
    else
        worker_message(w, true, "Couldn't delete profile: %s", err.msg);
}

static void restore_profile(Worker *w, const Profile *p) {
    Arena t = {0};
    Err err;
    if (profile_save(&t, p, &err))
        emit_profiles(w);
    else
        worker_message(w, true, "Couldn't restore profile: %s", err.msg);
    arena_release(&t);
}

// DisplayWidget Center keeps a different set of values for each product line.
static ProductLine line_for_export(Worker *w, const Profile *p) {
    ProductLine line = p->model ? product_line(p->model) : LINE_UNKNOWN;
    const Monitor *active = worker_monitor(w, w->active);
    return line == LINE_UNKNOWN && active ? active->line : line;
}

static void export_profile(Worker *w, const Command *c) {
    Arena t = {0};
    Profile p;
    Err err;
    bool ok = profile_load(&t, c->text, &p, &err)
              && (c->on ? profile_export_dwc(&p, line_for_export(w, &p), c->path, &err)
                        : profile_export(&p, c->path, &err));
    if (ok)
        worker_message(w, false, "Exported \"%s\" to %s", c->text, c->path);
    else
        worker_message(w, true, "Export failed: %s", err.msg);
    arena_release(&t);
}

static void import_profile(Worker *w, const char *path) {
    Arena t = {0};
    Profile p;
    Err err;
    if (profile_import(&t, path, &p, &err)) {
        emit_profiles(w);
        worker_message(w, false, "Imported profile \"%s\"", p.name);
    } else {
        worker_message(w, true, "Import failed: %s", err.msg);
    }
    arena_release(&t);
}

static void run_cli(Worker *w, Command *c) {
    DaemonCall *call = c->call;
    c->call = NULL;
    daemon_call_answer(call, worker_cli(w, daemon_call_arena(call), daemon_call_request(call)));
}

static void handle_command(Worker *w, Command *c) {
    w->seq = c->seq;
    switch (c->kind) {
    case CMD_SHUTDOWN: worker_undim(w); break;
    case CMD_SETTINGS: use_settings(w, c->data); break;
    case CMD_PROFILE_SAVE: save_profile(w, c->monitor, c->text); break;
    case CMD_PROFILE_APPLY: worker_apply_profile(w, c->monitor, c->text, c->keep); break;
    case CMD_PROFILE_DELETE: delete_profile(w, c->text); break;
    case CMD_PROFILE_RESTORE: restore_profile(w, c->data); break;
    case CMD_PROFILE_EXPORT: export_profile(w, c); break;
    case CMD_PROFILE_IMPORT: import_profile(w, c->path); break;
    case CMD_CLI: run_cli(w, c); break;
    case CMD_APPSYNC:
    case CMD_SCHEDULE:
    case CMD_ZENSCREEN:
    case CMD_BAR_AUTOMATION:
    case CMD_INSTALLED_APPS: worker_automation_command(w, c); break;
    default:
        if (c->kind < CMD_PROFILE_SAVE)
            worker_monitor_command(w, c);
        else
            worker_device_command(w, c);
    }
}

// ---- timers

static u64 timer_period(const Worker *w, WorkerTimer t) {
    switch (t) {
    case TIMER_APPSYNC:
        return CLAMP(w->settings.appsync_poll_ms, APPSYNC_POLL_MIN_MS, APPSYNC_POLL_MAX_MS);
    case TIMER_IDLE: return 2000;
    case TIMER_ROTATE: return 3000;
    case TIMER_DISPLAYS:
    case TIMER_BAR: return 5000;
    case TIMER_SCHEDULE:
    case TIMER_PERIPHERALS: return 15000;
    case TIMER_UPDATE: return 6 * 3600 * 1000;
    case TIMER_COUNT: break;
    }
    return 0;
}

// A timer that nobody needs is off, and starts from the beginning when it is needed again.
static void arm_timers(Worker *w, u64 now) {
    for (int t = 0; t < TIMER_COUNT; t++) {
        u64 latest = now + timer_period(w, (WorkerTimer)t);
        if (!worker_timer_needed(w, (WorkerTimer)t))
            w->due[t] = 0;
        else if (!w->due[t] || w->due[t] > latest)
            w->due[t] = latest;
    }
}

static bool is_due(Worker *w, WorkerTimer t, u64 now) {
    if (!w->due[t] || now < w->due[t]) return false;
    w->due[t] = now + timer_period(w, t);
    return true;
}

static void run_due_timers(Worker *w) {
    u64 now = now_ms();
    arm_timers(w, now);
    // Both look at the running programs, so that list is made once for the two, and only when it is
    // needed.
    bool appsync = is_due(w, TIMER_APPSYNC, now), bar = is_due(w, TIMER_BAR, now);
    Arena t = {0};
    RunningApps apps = {0};
    if (appsync || (bar && worker_bar_needs_apps(w))) apps = running_apps(&t);
    if (appsync) worker_poll_appsync(w, &apps);
    if (is_due(w, TIMER_SCHEDULE, now)) worker_poll_schedule(w);
    if (is_due(w, TIMER_IDLE, now)) worker_poll_idle(w);
    Command next;
    if (!commands_peek(&next) && is_due(w, TIMER_DISPLAYS, now)) worker_check_displays(w);
    if (is_due(w, TIMER_ROTATE, now)) worker_poll_rotation(w);
    if (bar) {
        worker_poll_lightbar(w, &apps);
        worker_poll_zenscreen(w);
    }
    if (is_due(w, TIMER_PERIPHERALS, now)) worker_reconnect(w);
    if (is_due(w, TIMER_UPDATE, now)) worker_check_update(w, false);
    arena_release(&t);
#ifndef _WIN32
    worker_poll_dial(w);
#endif
}

// How long nothing has to be done, unless a command arrives.
static u32 idle_wait(Worker *w) {
    enum { LONGEST_MS = 60000, DIAL_MS = 250 };
    u64 now = now_ms(), until = now + LONGEST_MS;
#ifndef _WIN32
    if (w->has_dial) until = now + DIAL_MS;
#endif
    arm_timers(w, now);
    for (int t = 0; t < TIMER_COUNT; t++)
        if (w->due[t]) until = MIN(until, w->due[t]);
    return until > now ? (u32)(until - now) : 0;
}

// ---- the thread

static struct {
    Mutex lock;
    Cond ended;
    Thread thread;
    Settings settings;
    bool all_vcp, started, running;
} worker_thread = {.lock = MUTEX_INIT, .ended = COND_INIT};

static void start_monitors(Worker *w) {
    emit_profiles(w);
    worker_emit_automation(w);
    worker_emit_os(w);
    worker_discover(w, false);
}

// Later, because people wait for their monitor and not for these.
static void start_devices(Worker *w) {
    enum { FIRST_UPDATE_CHECK_MS = 3000 };
    worker_emit_icc(w);
    worker_refresh_lightbar(w);
    worker_refresh_dial(w);
    worker_poll_schedule(w);
    if (w->settings.auto_check_updates) w->due[TIMER_UPDATE] = now_ms() + FIRST_UPDATE_CHECK_MS;
}

static void worker_loop(void *arg) {
    static Worker worker;
    Worker *w = &worker;
    (void)arg;
    bool devices_started = false, stop = false;
    worker_init(w, &worker_thread.settings, worker_thread.all_vcp);
    start_monitors(w);
    while (!stop) {
        Command c;
        if (commands_pop(&c)) {
            stop = c.kind == CMD_SHUTDOWN;
            handle_command(w, &c);
            command_release(&c);
        } else if (worker_load_next(w)) {
            // One monitor at a time, so that commands get their turn.
        } else if (!devices_started) {
            devices_started = true;
            start_devices(w);
        } else {
            commands_wait(idle_wait(w));
        }
        if (!stop) run_due_timers(w);
    }
    worker_free(w);
    mutex_lock(&worker_thread.lock);
    worker_thread.running = false;
    cond_signal(&worker_thread.ended);
    mutex_unlock(&worker_thread.lock);
}

void worker_start(const Settings *s, bool all_vcp) {
    commands_open();
    worker_thread.settings = *s;
    worker_thread.all_vcp = all_vcp;
    worker_thread.running = true;
    worker_thread.started = thread_start(&worker_thread.thread, worker_loop, NULL);
}

bool worker_stop(u32 timeout_ms) {
    u64 now = now_ms(), deadline = now + timeout_ms;
    if (!worker_thread.started) return true;
    commands_push((Command){.kind = CMD_SHUTDOWN});
    mutex_lock(&worker_thread.lock);
    while (worker_thread.running && now < deadline) {
        cond_wait(&worker_thread.ended, &worker_thread.lock, (u32)(deadline - now));
        now = now_ms();
    }
    bool ended = !worker_thread.running;
    mutex_unlock(&worker_thread.lock);
    if (ended) {
        thread_join(worker_thread.thread);
        worker_thread.started = false;
    }
    commands_close();
    return ended;
}
