// A desk for the tests of what works on it: monitors that are only numbers in memory, and functions
// in place of desk.c, change.c and channel.c that note down what they are asked for.
#pragma once
#include "base/buf.h"
#include "base/clock.h"
#include "base/thread.h"
#include "check.h"
#include "monitor/codes.h"
#include "service/change.h"
#include "system/idle.h"
#include <string.h>

// ---- the notes

// Everything that happened since take_notes(), as "message Saved; set 0 brightness 40; ". Any
// thread may add to it.
static struct {
    Mutex lock;
    Arena arena;
    Buf text;
} notes = {.lock = MUTEX_INIT};

PRINTF(1, 2) static inline void note(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    mutex_lock(&notes.lock);
    notes.text.arena = &notes.arena;
    buf_vfmt(&notes.text, fmt, args);
    buf_puts(&notes.text, "; ");
    mutex_unlock(&notes.lock);
    va_end(args);
}
static inline const char *take_notes(Arena *a) {
    mutex_lock(&notes.lock);
    notes.text.arena = &notes.arena;
    const char *text = str_dup(a, buf_str(&notes.text));
    notes.text.len = 0;
    mutex_unlock(&notes.lock);
    return text;
}
// The same, for notes of another thread: waits until one has this in it.
static inline const char *take_notes_with(Arena *a, const char *what) {
    enum { PATIENCE_MS = 5000 };
    for (u64 start = now_ms(); now_ms() - start < PATIENCE_MS; sleep_ms(1)) {
        mutex_lock(&notes.lock);
        notes.text.arena = &notes.arena;
        bool is_there = strstr(buf_str(&notes.text), what);
        mutex_unlock(&notes.lock);
        if (is_there) break;
    }
    return take_notes(a);
}
static inline void forget_notes(void) {
    mutex_lock(&notes.lock);
    arena_release(&notes.arena);
    notes.text = (Buf){0};
    mutex_unlock(&notes.lock);
}

// ---- the monitors

struct Ddc {
    const char *caps;
    bool has[256], is_silent;
    Vcp values[256];
    size_t reads;
};

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    d->reads++;
    *out = d->values[code];
    return (d->has[code] && !d->is_silent) || fail(err, "0x%02X unsupported", code);
}
bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    if (!d->has[code] || d->is_silent) return fail(err, "the monitor refused");
    d->values[code].current = value;
    return true;
}
char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    if (!d->caps) fail(err, "no capabilities");
    return str_dup(a, d->caps);
}
bool ddc_is_silent(const Ddc *d) {
    return d->is_silent;
}
void ddc_set_sleep_multiplier(Ddc *d, double multiplier) {
    (void)d, (void)multiplier;
}
void ddc_close(Ddc *d) {
    (void)d;
}
Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    (void)options;
    *count = 0;
    return NEW(a, Display);
}
char *ddc_hint(Arena *a) {
    return str_dup(a, "");
}

enum { DESK_MAX = 4 };
static Ddc wires[DESK_MAX];
static Monitor monitors[DESK_MAX];
static Seat seats[DESK_MAX];
static Preferences preferences;
static Desk desk;

// `values`: "10=40/100 DC=5/0x20A", codes in hex, each with its value and maximum.
static inline MonitorHandle add_monitor(const char *id, const char *model, const char *caps,
                                        const char *values) {
    size_t at = desk.seat_count++;
    Ddc *wire = &wires[at];
    *wire = (Ddc){.caps = caps};
    for (char *p = (char *)values; *p; p += strspn(p, " ")) {
        u8 code = (u8)strtoul(p, &p, 16);
        u16 current = (u16)strtoul(p + 1, &p, 0), max = (u16)strtoul(p + 1, &p, 0);
        wire->has[code] = true;
        wire->values[code] = (Vcp){current, max};
    }
    Display display = {.ddc = wire, .id = id, .has_edid = true};
    copy_text(display.edid.manufacturer, sizeof display.edid.manufacturer, "AUS");
    copy_text(display.edid.name, sizeof display.edid.name, model);
    display.edid.has_name = true;
    monitor_open(&monitors[at], &display);
    monitors[at].no_pauses = true;
    seats[at] = (Seat){.monitor = &monitors[at], .id = id, .model = model, .is_read = true};
    desk.seats = seats;
    desk.found = monitors;
    desk.found_count = desk.seat_count;
    return (MonitorHandle)at;
}
// Only the last one, because the others have to stay where they are.
static inline void unplug_last_monitor(void) {
    seats[--desk.found_count].monitor = NULL;
}
static inline void plug_last_monitor_in(void) {
    seats[desk.found_count].monitor = &monitors[desk.found_count];
    desk.found_count++;
}
static inline u16 value_of(MonitorHandle h, u8 code) {
    return wires[h].values[code].current;
}

static inline void open_desk(void) {
    preferences = preferences_defaults();
    desk = (Desk){.preferences = &preferences, .shown = 0};
}
static inline void clear_desk(void) {
    for (size_t i = 0; i < desk.seat_count; i++)
        monitor_close(&monitors[i]);
    desk = (Desk){0};
    forget_notes();
}

// ---- in place of desk.c

Monitor *desk_monitor(const Desk *d, MonitorHandle handle) {
    return handle >= 0 && handle < (MonitorHandle)d->seat_count ? d->seats[handle].monitor : NULL;
}
MonitorHandle desk_handle(const Desk *d, const Monitor *m) {
    for (size_t i = 0; i < d->seat_count; i++)
        if (d->seats[i].monitor == m) return (MonitorHandle)i;
    return NO_MONITOR;
}
size_t desk_meant(const Desk *d, const char *model, Arena *a, MonitorHandle **out) {
    size_t count = 0;
    *out = NEW_ARRAY(a, MonitorHandle, d->seat_count);
    for (MonitorHandle h = 0; h < (MonitorHandle)d->seat_count; h++) {
        const Monitor *m = desk_monitor(d, h);
        bool is_meant = !model                 ? h == d->shown
                        : str_eq(model, "all") ? true
                                               : m && model_is(m->model.name, model);
        if (m && is_meant) (*out)[count++] = h;
    }
    return count;
}
void desk_read(Desk *d, MonitorHandle handle) {
    (void)d;
    note("read %d", handle);
}
bool desk_publish(Desk *d, MonitorHandle handle, const SettingId *ids, size_t count) {
    for (size_t i = 0; i < count; i++)
        note("publish %d %s", handle, setting_key(ids[i]));
    return desk_monitor(d, handle);
}

bool desk_answers(Desk *d, MonitorHandle handle) {
    Vcp unused;
    Monitor *m = desk_monitor(d, handle);
    return m && monitor_read_code(m, VCP_BRIGHTNESS, &unused, NULL);
}
bool desk_is_read(const Desk *d) {
    for (size_t i = 0; i < d->seat_count; i++)
        if (d->seats[i].monitor && !d->seats[i].is_read) return false;
    return true;
}

// ---- in place of change.c

static inline bool carry_out(Desk *d, MonitorHandle handle, Edit edit, Attempt attempt,
                             const char *how) {
    Err err;
    Monitor *m = desk_monitor(d, handle);
    note("%s%s %d %s %s%d", how, attempt == RETRY ? " again" : "", handle, setting_key(edit.id),
         edit.kind == EDIT_STEP && edit.amount > 0 ? "+" : "", edit.amount);
    if (m && monitor_edit(m, edit, NULL, &err)) return true;
    note("failed: %s", m ? err.msg : "gone");
    return false;
}
bool change_carry_out(Desk *d, MonitorHandle handle, Edit edit, Attempt attempt) {
    return carry_out(d, handle, edit, attempt, "set");
}
bool change_carry_out_alone(Desk *d, MonitorHandle handle, Edit edit, Attempt attempt) {
    return carry_out(d, handle, edit, attempt, "set alone");
}
bool change_apply_profile(Desk *d, MonitorHandle handle, const char *name, bool keep,
                          Attempt attempt) {
    note("%s%s %d profile %s", keep ? "set" : "try", attempt == RETRY ? " again" : "", handle,
         name);
    return desk_monitor(d, handle) && !wires[handle].is_silent;
}
void change_follow_up(Desk *d, MonitorHandle handle, SettingId id, const Effect *effect) {
    (void)d, (void)effect;
    note("follow up %d %s", handle, id == SETTING_NONE ? "all" : setting_key(id));
}

// ---- in place of channel.c

static inline const char *or_none(const char *text) {
    return text ? text : "none";
}
static inline void note_event(const Event *e) {
    switch (e->kind) {
    case EVENT_IDLE_DIMMED: note("dimmed %s", e->idle_dimmed.on ? "on" : "off"); break;
    case EVENT_SCHEDULE: note("schedule %s", or_none(e->schedule.active)); break;
    case EVENT_PROGRAM_RULES: note("rule %s", or_none(e->program_rules.active)); break;
    case EVENT_BATTERY_OPTIONS: note("battery options"); break;
    case EVENT_LIGHTBAR:
        note("light bar %s", e->lightbar ? or_none(e->lightbar->active_preset) : "gone");
        break;
    case EVENT_LIGHTBAR_RULES: note("light bar rules %zu", e->lightbar_rules.program_count); break;
    case EVENT_DIAL: note("dial %s", e->dial ? dial_mode_name(e->dial->mode) : "gone"); break;
    case EVENT_PROFILES: note("profiles %zu", e->profiles.count); break;
    case EVENT_COMPUTER: note("computer %zu", e->computer.display_count); break;
    case EVENT_COLOR_PROFILES: note("colour profiles %zu", e->color_profiles.count); break;
    case EVENT_PROGRAMS: note("programs %zu", e->programs.count); break;
    case EVENT_SHOW: note("show %d %s", e->show.monitor, or_none(e->show.page)); break;
    case EVENT_MENU_KEYS: note("menu keys %s", e->menu_keys.on ? "on" : "off"); break;
    case EVENT_FIRMWARE: note("firmware %d %s", e->monitor, e->firmware.model); break;
    case EVENT_COLOR_REPORT:
        note("colour report %d %s", e->monitor, e->color_report->serial);
        break;
    case EVENT_UPDATE:
        note("update %s%s", e->update.info.tag, e->update.by_hand ? " by hand" : "");
        break;
    case EVENT_UPDATE_CHECK_FAILED: note("no update check: %s", e->text); break;
    case EVENT_UPDATE_PROGRESS: note("%s", e->text); break;
    case EVENT_UPDATE_DONE:
        note("update done: %s%s", e->update_done.message, e->update_done.restarting ? "" : "?");
        break;
    case EVENT_UPDATE_FAILED: note("update failed: %s", e->text); break;
    default: note("event %d", e->kind); break;
    }
}
void event_send(Event e) {
    note_event(&e);
    arena_release(&e.arena);
}
void event_message(bool is_error, const char *fmt, ...) {
    Arena t = {0};
    Buf text = {.arena = &t};
    va_list args;
    va_start(args, fmt);
    buf_vfmt(&text, fmt, args);
    va_end(args);
    note("%s %s", is_error ? "error" : "message", buf_str(&text));
    arena_release(&t);
}
