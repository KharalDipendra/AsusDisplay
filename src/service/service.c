// See service.h. The thread does one thing at a time. A request goes first, then what is due, and
// then a monitor that was not read yet. It sleeps when there is nothing of the three.
#include "service.h"
#include "autopilot.h"
#include "baseline.h"
#include "calls.h"
#include "change.h"
#include "channel.h"
#include "computer.h"
#include "downloads.h"
#include "gadget_care.h"
#include "polling.h"
#include "profiles.h"
#include "server.h"
#include "shortcut_actions.h"
#include "base/clock.h"
#include "base/memory.h"
#include "base/thread.h"
#include "remote/report.h"
#include <stdlib.h>

// In the order in which they run when several are due.
typedef enum {
    TIMER_PROGRAMS,
    TIMER_SCHEDULE,
    TIMER_IDLE,
    TIMER_DISPLAYS,
    TIMER_ROTATION,
    TIMER_LIGHTBAR,
    TIMER_BATTERY,
    TIMER_GADGET_SEARCH,
    TIMER_UPDATE,
    TIMER_DIAL,
    TIMER_COUNT,
} Timer;

typedef struct {
    Preferences preferences;
    Desk desk;
    Autopilot autopilot;
    GadgetCare gadgets;
    ShortcutActions shortcuts;
    // The rest was started, after all monitors were read: people wait for those.
    bool is_settled;
    // When each timer runs next. 0 while nobody needs it.
    u64 due[TIMER_COUNT];
} Service;

// ---- timers

static bool is_needed(const Service *s, Timer t) {
    switch (t) {
    case TIMER_PROGRAMS: return autopilot_needs_programs(&s->autopilot);
    case TIMER_SCHEDULE: return s->is_settled && autopilot_needs_schedule(&s->autopilot);
    case TIMER_IDLE: return autopilot_needs_idle(&s->autopilot);
    case TIMER_DISPLAYS: return MUST_WATCH_DISPLAYS;
    case TIMER_ROTATION: return autopilot_needs_rotation(&s->autopilot);
    case TIMER_LIGHTBAR: return gadgets_need_lightbar_rules(&s->gadgets);
    case TIMER_BATTERY: return autopilot_needs_battery(&s->autopilot);
    case TIMER_GADGET_SEARCH: return s->is_settled && gadgets_need_search(&s->gadgets);
    case TIMER_UPDATE: return s->is_settled && s->preferences.auto_check_updates;
    case TIMER_DIAL: return MUST_READ_DIAL && s->gadgets.has_dial;
    case TIMER_COUNT: break;
    }
    return false;
}

static u32 period_ms(const Service *s, Timer t) {
    switch (t) {
    case TIMER_PROGRAMS:
        return CLAMP(s->preferences.program_poll_ms, PROGRAM_POLL_MIN_MS, PROGRAM_POLL_MAX_MS);
    case TIMER_SCHEDULE: return 15000;
    case TIMER_IDLE: return 2000;
    case TIMER_DISPLAYS: return 5000;
    case TIMER_ROTATION: return 3000;
    case TIMER_LIGHTBAR: return 5000;
    case TIMER_BATTERY: return 5000;
    case TIMER_GADGET_SEARCH: return s->gadgets.search_pause_ms;
    case TIMER_UPDATE: return 6 * 60 * 60 * 1000;
    case TIMER_DIAL: return 250;
    case TIMER_COUNT: break;
    }
    return 0;
}

static void restart_timer(Service *s, Timer t) {
    s->due[t] = now_ms() + period_ms(s, t);
}

// One that was off begins with a whole period. A period that got shorter counts at once.
static void set_timers(Service *s) {
    u64 now = now_ms();
    for (Timer t = 0; t < TIMER_COUNT; t++) {
        u64 latest = now + period_ms(s, t);
        if (!is_needed(s, t))
            s->due[t] = 0;
        else if (!s->due[t] || s->due[t] > latest)
            s->due[t] = latest;
    }
}

static bool is_due(Service *s, Timer t) {
    if (!s->due[t] || now_ms() < s->due[t]) return false;
    restart_timer(s, t);
    return true;
}

static void check_displays(Service *s) {
    if (!desk_check_displays(&s->desk)) return;
    computer_publish();
    gadgets_search_soon(&s->gadgets);
}

// Both look at the running programs. Making that list takes a while, so it is made once for the
// two, and only when one of them needs it.
static void follow_programs(Service *s) {
    bool rules = is_due(s, TIMER_PROGRAMS), lightbar = is_due(s, TIMER_LIGHTBAR);
    bool lightbar_looks = lightbar && gadgets_need_programs(&s->gadgets);
    Arena t = {0};
    RunningApps running = {0};
    if (rules || lightbar_looks) running = running_apps(&t);
    if (rules) autopilot_follow_programs(&s->autopilot, &running);
    if (lightbar) gadgets_follow_rules(&s->gadgets, lightbar_looks ? &running : NULL);
    arena_release(&t);
}

static void run_due_timers(Service *s) {
    set_timers(s);
    follow_programs(s);
    if (is_due(s, TIMER_SCHEDULE)) autopilot_follow_schedule(&s->autopilot);
    if (is_due(s, TIMER_IDLE)) autopilot_follow_idle(&s->autopilot);
    if (is_due(s, TIMER_DISPLAYS)) check_displays(s);
    if (is_due(s, TIMER_ROTATION)) autopilot_follow_rotation(&s->autopilot);
    if (is_due(s, TIMER_BATTERY)) autopilot_care_for_batteries(&s->autopilot);
    if (is_due(s, TIMER_GADGET_SEARCH)) gadgets_search(&s->gadgets);
    if (is_due(s, TIMER_UPDATE)) downloads_check_update(false);
    if (is_due(s, TIMER_DIAL)) gadgets_read_dial(&s->gadgets, &s->shortcuts);
}

// How long there is nothing to do, unless a request comes.
static u32 time_to_sleep(Service *s) {
    enum { LONGEST_MS = 60000 };
    set_timers(s);
    u64 now = now_ms(), until = now + LONGEST_MS;
    for (Timer t = 0; t < TIMER_COUNT; t++)
        if (s->due[t]) until = MIN(until, s->due[t]);
    return until > now ? (u32)(until - now) : 0;
}

// ---- requests

static void use_preferences(Service *s, const Preferences *new) {
    Preferences before = s->preferences;
    s->preferences = *new;
    s->preferences.sleep_multiplier = sane_sleep_multiplier(new->sleep_multiplier);
    autopilot_preferences_changed(&s->autopilot, &before);
    for (size_t i = 0; i < s->desk.found_count; i++)
        monitor_set_sleep_multiplier(&s->desk.found[i], s->preferences.sleep_multiplier);
}

static void edit(Service *s, const Request *r) {
    shortcut_notice_edit(&s->shortcuts, &s->desk, r->monitor, r->edit.edit);
    change_carry_out_request(&s->desk, r);
}

static void carry_out_shortcut(Service *s, const Request *r) {
    MonitorHandle monitor = r->shortcut.under_mouse ? desk_under_mouse(&s->desk) : r->monitor;
    shortcut_carry_out(&s->shortcuts, &s->desk, r->shortcut.id, monitor);
}

static void read_if_new(Desk *d, MonitorHandle handle) {
    if (desk_monitor(d, handle) && !d->seats[handle].is_read) desk_read(d, handle);
}

static void send_device_report(const Desk *d, MonitorHandle handle) {
    Monitor *m = desk_monitor(d, handle);
    if (!m) return;
    Event e = {.kind = EVENT_DEVICE_REPORT, .monitor = handle};
    e.text = device_report(&e.arena, m);
    event_send(e);
}

static void revert_and_quit(Service *s) {
    baseline_restore_all(&s->desk);
    event_send((Event){.kind = EVENT_READY_TO_QUIT});
}

static void check_update(Service *s, bool by_hand) {
    restart_timer(s, TIMER_UPDATE);
    downloads_check_update(by_hand);
}

static void rotate(Service *s, const Request *r) {
    computer_request(&s->desk, r);
    // The size of the display is another one now. That is no reason to look for monitors.
    desk_note_displays(&s->desk);
}

static bool changes_monitors(const Query *q) {
    return q->kind == QUERY_SET || q->kind == QUERY_APPLY_PROFILE;
}

// Writes to a monitor, or takes note of all it has.
static bool must_be_undimmed(const Request *r) {
    switch (r->kind) {
    case REQUEST_EDIT:
    case REQUEST_SHORTCUT:
    case REQUEST_COMPARE:
    case REQUEST_KEEP:
    case REQUEST_REVERT:
    case REQUEST_REVERT_AND_QUIT:
    case REQUEST_SAVE_PROFILE:
    case REQUEST_APPLY_PROFILE: return true;
    case REQUEST_CALL: return changes_monitors(call_query(r->call));
    default: return false;
    }
}

// The tool changes monitors without going through change.c, which would end a comparison first.
static void answer_call(Desk *d, Call *call) {
    if (changes_monitors(call_query(call)))
        for (MonitorHandle h = 0; h < (MonitorHandle)d->seat_count; h++)
            baseline_compare(d, h, false);
    calls_answer(d, call);
}

static void carry_out(Service *s, const Request *r) {
    Desk *d = &s->desk;
    if (must_be_undimmed(r)) autopilot_undim(&s->autopilot);
    switch (r->kind) {
    case REQUEST_PREFERENCES: use_preferences(s, &r->preferences); break;
    case REQUEST_FIND_MONITORS: desk_find(d, true); break;
    case REQUEST_CHECK_DISPLAYS: check_displays(s); break;
    case REQUEST_READ: read_if_new(d, r->monitor); break;
    case REQUEST_SHOWN: d->shown = r->monitor; break;
    case REQUEST_EDIT: edit(s, r); break;
    case REQUEST_SHORTCUT: carry_out_shortcut(s, r); break;
    case REQUEST_TOGGLE_MENU: menu_toggle(&s->shortcuts, d); break;
    case REQUEST_MENU_KEY: menu_press(&s->shortcuts, d, r->menu_key); break;
    case REQUEST_COMPARE: baseline_compare(d, r->monitor, r->compare.on); break;
    case REQUEST_KEEP: baseline_keep(d, r->monitor); break;
    case REQUEST_REVERT: baseline_restore(d, r->monitor); break;
    case REQUEST_REVERT_AND_QUIT: revert_and_quit(s); break;
    case REQUEST_DEVICE_REPORT: send_device_report(d, r->monitor); break;
    case REQUEST_APPLY_PROFILE:
        change_apply_profile(d, r->monitor, r->profile.name, r->profile.keep, FIRST_TRY);
        break;
    case REQUEST_PROGRAM_RULES: autopilot_set_program_rules(&s->autopilot, r); break;
    case REQUEST_SCHEDULE: autopilot_set_schedule(&s->autopilot, r); break;
    case REQUEST_BATTERY_OPTIONS: autopilot_set_battery_options(&s->autopilot, r); break;
    case REQUEST_ROTATE: rotate(s, r); break;
    case REQUEST_CHECK_UPDATE: check_update(s, r->check_update.by_hand); break;
    case REQUEST_CALL: answer_call(d, r->call); break;
    default:
        if (!gadgets_request(&s->gadgets, r) && !downloads_request(d, r) && !profiles_request(d, r))
            computer_request(d, r);
    }
}

// ---- the thread

static void open_all(Service *s) {
    profiles_publish();
    autopilot_open(&s->autopilot, &s->desk);
    gadgets_open(&s->gadgets, &s->desk);
    computer_publish();
    desk_find(&s->desk, false);
}

static void settle(Service *s) {
    enum { FIRST_UPDATE_CHECK_MS = 3000 };
    s->is_settled = true;
    computer_publish_color_profiles();
    gadgets_search(&s->gadgets);
    autopilot_follow_schedule(&s->autopilot);
    if (MUST_WATCH_DISPLAYS) desk_note_displays(&s->desk);
    s->due[TIMER_UPDATE] = now_ms() + FIRST_UPDATE_CHECK_MS;
}

static void close_all(Service *s) {
    autopilot_close(&s->autopilot);
    gadgets_close(&s->gadgets);
    desk_close(&s->desk);
}

// The next request. False when there is none yet, after doing one other thing instead.
static bool next_request(Service *s, Request *out) {
    if (request_take(out, 0)) return true;
    run_due_timers(s);
    menu_check_monitor(&s->shortcuts, &s->desk);
    if (desk_read_next(&s->desk) || change_read_rest(&s->desk)) return false;
    if (!s->is_settled) {
        settle(s);
        return false;
    }
    u32 sleep = time_to_sleep(s);
    return sleep && request_take(out, sleep);
}

static void serve(Service *s) {
    for (;;) {
        Request r;
        if (!next_request(s, &r)) continue;
        bool is_last = r.kind == REQUEST_STOP;
        if (!is_last) carry_out(s, &r);
        arena_release(&r.arena);
        if (is_last) return;
    }
}

// What service_stop() waits for.
static struct {
    Mutex lock;
    Cond ended;
    bool is_running;
    Thread thread;
} service = {.lock = MUTEX_INIT, .ended = COND_INIT};

static void run(void *arg) {
    Service *s = arg;
    open_all(s);
    serve(s);
    close_all(s);
    free(s);
    mutex_lock(&service.lock);
    service.is_running = false;
    cond_signal(&service.ended);
    mutex_unlock(&service.lock);
}

void service_start(const Preferences *preferences, bool list_missing, void (*wake)(void)) {
    Service *s = new_memory(sizeof *s);
    s->preferences = *preferences;
    s->preferences.sleep_multiplier = sane_sleep_multiplier(preferences->sleep_multiplier);
    s->shortcuts.menu_is_open_on = NO_MONITOR;
    desk_open(&s->desk, &s->preferences, list_missing);
    channel_open(wake);
    service.is_running = true;
    if (thread_start(&service.thread, run, s)) return;
    service.is_running = false;
    channel_close();
    free(s);
}

static bool wait_for_end(u32 timeout_ms) {
    u64 now = now_ms(), latest = now + timeout_ms;
    mutex_lock(&service.lock);
    while (service.is_running && now < latest) {
        cond_wait(&service.ended, &service.lock, (u32)(latest - now));
        now = now_ms();
    }
    bool has_ended = !service.is_running;
    mutex_unlock(&service.lock);
    return has_ended;
}

bool service_stop(u32 timeout_ms) {
    // 0 when it never started or was stopped before.
    if (!request_send((Request){.kind = REQUEST_STOP})) return true;
    bool has_ended = wait_for_end(timeout_ms);
    if (has_ended) thread_join(service.thread);
    channel_close();
    return has_ended;
}
