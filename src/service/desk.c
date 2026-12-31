// See desk.h.
#include "desk.h"
#include "base/memory.h"
#include "base/text.h"
#include "monitor/codes.h"
#include "monitor/finder.h"
#include <stdlib.h>
#include <string.h>

// ---- opening and closing

void desk_open(Desk *d, const Preferences *preferences, bool list_missing) {
    *d = (Desk){.preferences = preferences, .list_missing = list_missing, .shown = NO_MONITOR};
}

static void close_monitors(Desk *d) {
    for (size_t i = 0; i < d->seat_count; i++)
        d->seats[i].monitor = NULL;
    monitors_close(d->found, d->found_count);
    arena_release(&d->found_arena);
    d->found = NULL;
    d->found_count = 0;
}

void desk_close(Desk *d) {
    close_monitors(d);
    free(d->seats);
    arena_release(&d->displays_arena);
    arena_release(&d->arena);
    *d = (Desk){.shown = NO_MONITOR};
}

// ---- which one

Monitor *desk_monitor(const Desk *d, MonitorHandle handle) {
    return handle >= 0 && (size_t)handle < d->seat_count ? d->seats[handle].monitor : NULL;
}

MonitorHandle desk_handle(const Desk *d, const Monitor *m) {
    for (size_t i = 0; m && i < d->seat_count; i++)
        if (d->seats[i].monitor == m) return (MonitorHandle)i;
    return NO_MONITOR;
}

// The one on screen, or the first one while the app shows none.
static MonitorHandle shown_or_first(const Desk *d) {
    if (desk_monitor(d, d->shown)) return d->shown;
    return d->found_count ? desk_handle(d, &d->found[0]) : NO_MONITOR;
}

size_t desk_meant(const Desk *d, const char *model, Arena *a, MonitorHandle **out) {
    size_t count = 0;
    *out = NEW_ARRAY(a, MonitorHandle, d->found_count + 1);
    if (!model) {
        **out = shown_or_first(d);
        return **out != NO_MONITOR;
    }
    for (size_t i = 0; i < d->found_count; i++)
        if (str_eq(model, "all") || str_eqi(model, d->found[i].model.name))
            (*out)[count++] = desk_handle(d, &d->found[i]);
    return count;
}

MonitorHandle desk_under_mouse(const Desk *d) {
    Arena t = {0};
    MonitorHandle handle = NO_MONITOR;
    const char *id = os_monitor_under_cursor(&t);
    for (size_t i = 0; id && handle == NO_MONITOR && i < d->found_count; i++)
        if (same_display(d->found[i].id, id)) handle = desk_handle(d, &d->found[i]);
    arena_release(&t);
    return handle == NO_MONITOR ? shown_or_first(d) : handle;
}

// ---- finding

static Monitor *look_for_monitors(const Desk *d, Arena *a, size_t *count) {
    DdcOptions options = DDC_DEFAULTS;
    options.sleep_multiplier = d->preferences->sleep_multiplier;
    return monitors_find(a, &options, count);
}

static const char *serial_of(const Monitor *m) {
    return m->has_edid && m->edid.has_serial ? m->edid.serial : NULL;
}

static Seat *add_seat(Desk *d, const Monitor *m) {
    d->seats = grown_list(d->seats, &d->seat_room, d->seat_count + 1, sizeof *d->seats);
    Seat *seat = &d->seats[d->seat_count++];
    *seat = (Seat){
        .id = str_dup(&d->arena, m->id),
        .model = str_dup(&d->arena, m->model.name),
        .serial = str_dup(&d->arena, serial_of(m)),
    };
    return seat;
}

// Another monitor at the same connector is another monitor.
static Seat *seat_for(Desk *d, const Monitor *m) {
    for (size_t i = 0; i < d->seat_count; i++) {
        Seat *seat = &d->seats[i];
        if (!seat->monitor && str_eq(seat->id, m->id) && str_eq(seat->model, m->model.name)
            && str_eq(seat->serial, serial_of(m)))
            return seat;
    }
    return add_seat(d, m);
}

// Its baseline stays: the user has not kept anything since.
static void sit_down(Desk *d, Monitor *m) {
    Seat *seat = seat_for(d, m);
    seat->monitor = m;
    seat->is_read = seat->is_lost = false;
}

static void publish_monitors(const Desk *d) {
    Event e = {.kind = EVENT_MONITORS};
    e.monitors.at = NEW_ARRAY(&e.arena, MonitorInfo, d->found_count);
    e.monitors.count = d->found_count;
    for (size_t i = 0; i < d->found_count; i++) {
        const Monitor *m = &d->found[i];
        MonitorInfo *info = &e.monitors.at[i];
        *info = (MonitorInfo){
            .handle = desk_handle(d, m),
            .id = str_dup(&e.arena, m->id),
            .connector = str_dup(&e.arena, m->connector),
            .serial = str_dup(&e.arena, serial_of(m)),
            .model = m->model,
        };
        info->model.name = str_dup(&e.arena, m->model.name);
    }
    if (!d->found_count) e.monitors.hint = ddc_hint(&e.arena);
    event_send(e);
    // The app begins anew with each monitor.
    for (size_t i = 0; i < d->seat_count; i++)
        if (d->seats[i].monitor && d->seats[i].undo.is_comparing)
            desk_tell_comparing(d, (MonitorHandle)i);
}

// Takes over the monitors and the arena they live in.
static void use_monitors(Desk *d, Arena arena, Monitor *found, size_t count) {
    close_monitors(d);
    d->found_arena = arena;
    d->found = found;
    d->found_count = count;
    for (size_t i = 0; i < count; i++)
        sit_down(d, &found[i]);
    publish_monitors(d);
}

void desk_find(Desk *d, bool forget) {
    if (forget) {
        caps_cache_clear();
        for (size_t i = 0; i < d->seat_count; i++)
            d->seats[i].was_searched = false;
    }
    // Nothing is compared with the old ones, unlike in desk_check_displays(), which has both open
    // for a moment.
    close_monitors(d);
    Arena arena = {0};
    size_t count;
    Monitor *found = look_for_monitors(d, &arena, &count);
    use_monitors(d, arena, found, count);
}

// A restart of the graphics driver gives a monitor a new address, so one that stopped answering is
// looked for again, but only once.
void desk_recover(Desk *d, MonitorHandle handle) {
    if (!desk_monitor(d, handle)) return;
    Seat *seat = &d->seats[handle];
    if (!seat->was_searched) {
        seat->was_searched = true;
        desk_find(d, false);
        return;
    }
    seat->is_lost = true;
    Event e = {.kind = EVENT_LOST, .monitor = handle};
    e.lost.hint = ddc_hint(&e.arena);
    event_send(e);
}

bool desk_answers(Desk *d, MonitorHandle handle) {
    Monitor *m = desk_monitor(d, handle);
    Vcp unused;
    if (!m || !monitor_read_code(m, VCP_BRIGHTNESS, &unused, NULL)) return false;
    Seat *seat = &d->seats[handle];
    if (seat->is_lost) seat->is_lost = seat->was_searched = seat->is_read = false;
    return true;
}

// ---- when the displays change

static bool same_displays(const Desk *d, const OsDisplay *displays, size_t count) {
    if (!d->displays || count != d->display_count) return false;
    for (size_t i = 0; i < count; i++) {
        const OsDisplay *a = &d->displays[i], *b = &displays[i];
        if (!str_eq(a->id, b->id) || a->width != b->width || a->height != b->height) return false;
    }
    return true;
}

void desk_note_displays(Desk *d) {
    arena_reset(&d->displays_arena);
    d->displays = os_displays(&d->displays_arena, &d->display_count);
}

static bool same_monitors(const Desk *d, const Monitor *found, size_t count) {
    if (count != d->found_count) return false;
    for (size_t i = 0; i < count; i++) {
        const Monitor *a = &d->found[i], *b = &found[i];
        if (!str_eq(a->id, b->id) || !str_eq(a->model.name, b->model.name)
            || !str_eq(serial_of(a), serial_of(b)))
            return false;
    }
    return true;
}

static bool any_was_searched(const Desk *d) {
    for (size_t i = 0; i < d->found_count; i++)
        if (d->seats[desk_handle(d, &d->found[i])].was_searched) return true;
    return false;
}

// `m` is the same monitor as the one in `seat`, opened once more.
static bool has_come_back(const Seat *seat, Monitor *m) {
    Vcp unused;
    return seat->was_searched && monitor_read_code(m, VCP_BRIGHTNESS, &unused, NULL);
}

// `found` are the same monitors as before, opened once more. They are of use only if one of them
// answers again; then all are taken, because the old ones live in one arena.
static void take_recovered(Desk *d, Arena arena, Monitor *found, size_t count) {
    MonitorHandle *handles = NEW_ARRAY(&arena, MonitorHandle, count);
    bool any = false;
    for (size_t i = 0; i < count; i++) {
        handles[i] = desk_handle(d, &d->found[i]);
        Seat *seat = &d->seats[handles[i]];
        if (!has_come_back(seat, &found[i])) continue;
        seat->was_searched = seat->is_lost = seat->is_read = false;
        any = true;
    }
    if (!any) {
        monitors_close(found, count);
        arena_release(&arena);
        return;
    }
    close_monitors(d);
    d->found_arena = arena;
    d->found = found;
    d->found_count = count;
    for (size_t i = 0; i < count; i++)
        d->seats[handles[i]].monitor = &found[i];
}

bool desk_check_displays(Desk *d) {
    Arena arena = {0};
    size_t count;
    const OsDisplay *displays = os_displays(&arena, &count);
    bool same = same_displays(d, displays, count);
    arena_release(&arena);
    if (same && !any_was_searched(d)) return false;
    if (!same) desk_note_displays(d);

    Monitor *found = look_for_monitors(d, &arena, &count);
    if (same_monitors(d, found, count))
        take_recovered(d, arena, found, count);
    else
        use_monitors(d, arena, found, count);
    return !same;
}

// ---- telling the app about settings

// Collects what will be told about one monitor.
typedef struct {
    Desk *desk;
    MonitorHandle handle;
    Monitor *monitor;
    Event event;
    // How many settings can be read, and how many the monitor gave a value for.
    size_t readable, answered;
} Telling;

static Telling tell_about(Desk *d, MonitorHandle handle, size_t most) {
    Telling t = {.desk = d, .handle = handle, .monitor = desk_monitor(d, handle)};
    t.event = (Event){.kind = EVENT_SETTINGS, .monitor = handle};
    t.event.settings.at = NEW_ARRAY(&t.event.arena, SettingState, most);
    return t;
}

// Leaves the setting out when the monitor gives no value for it.
static void tell_setting(Telling *t, const Setting *s) {
    SettingState state = {.setting = s};
    if (s->kind != ACTION) {
        t->readable++;
        if (!monitor_read(t->monitor, s, &state.now, NULL)) return;
        t->answered++;
    }
    monitor_offered(t->monitor, s, state.offered);
    t->event.settings.at[t->event.settings.count++] = state;
}

static void tell_missing(Telling *t) {
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_setting(t->monitor, id);
        Lack lack = s ? monitor_lack(t->monitor, s) : LACK_NOTHING;
        if (!lack) continue;
        t->event.settings.at[t->event.settings.count++] = (SettingState){
            .setting = s, .lack = lack, .offered = {~0ull, ~0ull}};
    }
}

static void drop(Telling *t) {
    arena_release(&t->event.arena);
}

// What was just told is the monitor's answer of this round, so nothing is asked again.
static void keep_told(const Telling *t, const Kept *kept) {
    for (size_t i = 0; i < t->event.settings.count; i++) {
        const Setting *s = t->event.settings.at[i].setting;
        if (s->id == kept->id || effect_touches(kept->effect, s))
            undo_take_setting(&t->desk->seats[t->handle].undo, t->monitor, s);
    }
}

static void send(Telling *t) {
    const Undo *undo = &t->desk->seats[t->handle].undo;
    for (size_t i = 0; i < t->event.settings.count; i++) {
        SettingState *state = &t->event.settings.at[i];
        state->has_base = undo_value(undo, state->setting, &state->base);
    }
    event_send(t->event);
}

static void set_outdated(Seat *seat, const SettingId *ids, size_t count, bool is_outdated) {
    for (size_t i = 0; i < count; i++)
        seat->is_outdated[ids[i]] = is_outdated;
}
void desk_note_outdated(Desk *d, MonitorHandle handle, const SettingId *ids, size_t count) {
    set_outdated(&d->seats[handle], ids, count, true);
}

void desk_tell_comparing(const Desk *d, MonitorHandle handle) {
    bool on = d->seats[handle].undo.is_comparing;
    event_send((Event){.kind = EVENT_COMPARING, .monitor = handle, .comparing.on = on});
}

Published desk_publish_with(Desk *d, MonitorHandle handle, const SettingId *ids, size_t count,
                            PublishOptions options) {
    if (!desk_monitor(d, handle)) return PUBLISHED_NOTHING;
    Telling t = tell_about(d, handle, count);
    t.event.settings.is_new_mode = options.is_new_mode;
    for (size_t i = 0; i < count; i++) {
        if (options.gives_way && request_waits_to_interrupt(handle)) {
            set_outdated(&d->seats[handle], ids, count, true);
            drop(&t);
            return PUBLISHED_NOT_WANTED;
        }
        const Setting *s = monitor_setting(t.monitor, ids[i]);
        bool changes_soon = options.gives_way && request_waits_for_edit(handle, ids[i]);
        if (s && !changes_soon) tell_setting(&t, s);
    }
    // Also those that gave no value: asking again would not help.
    set_outdated(&d->seats[handle], ids, count, false);
    if (!t.event.settings.count) {
        drop(&t);
        return PUBLISHED_NOTHING;
    }
    if (options.kept) keep_told(&t, options.kept);
    send(&t);
    return PUBLISHED;
}

bool desk_publish(Desk *d, MonitorHandle handle, const SettingId *ids, size_t count) {
    return desk_publish_with(d, handle, ids, count, (PublishOptions){0}) == PUBLISHED;
}

// ---- reading a whole monitor

// False when it gave way. It always does to the end of the program: reading takes seconds.
static bool read_all(Telling *t, bool gives_way) {
    Monitor *m = t->monitor;
    monitor_new_round(m);
    // The other values belong to the picture mode, so that comes first.
    const Setting *mode = monitor_supported(m, SETTING_MODE);
    Reading unused;
    if (mode) monitor_read(m, mode, &unused, NULL);
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(m, id);
        if (!s) continue;
        if (request_waits_to_stop()) return false;
        if (gives_way && request_waits_to_interrupt(t->handle)) return false;
        tell_setting(t, s);
    }
    return true;
}

static void keep_all(Desk *d, MonitorHandle handle) {
    if (undo_take(&d->seats[handle].undo, desk_monitor(d, handle), NULL))
        desk_tell_comparing(d, handle);
}

static void read_monitor(Desk *d, MonitorHandle handle, bool keep) {
    if (!desk_monitor(d, handle)) return;
    Seat *seat = &d->seats[handle];
    Telling t = tell_about(d, handle, 2 * SETTING_COUNT);
    seat->is_read = false;
    if (!read_all(&t, seat->undo.is_taken)) {
        drop(&t);
        // What waits may change the monitor, so this can't be put off. The app hears of it with the
        // next reading.
        if (keep) keep_all(d, handle);
        return;
    }
    seat->is_read = true;
    seat->awaits_mode = false;
    memset(seat->is_outdated, 0, sizeof seat->is_outdated);
    // It may still have given values that were read once and never change.
    if (t.readable && (!t.answered || monitor_is_silent(t.monitor))) {
        drop(&t);
        desk_recover(d, handle);
        return;
    }
    seat->was_searched = seat->is_lost = false;
    if (d->list_missing) tell_missing(&t);
    t.event.settings.is_all = true;
    if (keep)
        keep_all(d, handle);
    else if (!seat->undo.is_taken)
        undo_take(&seat->undo, t.monitor, NULL);
    send(&t);
}

void desk_read(Desk *d, MonitorHandle handle) {
    read_monitor(d, handle, false);
}
void desk_read_and_keep(Desk *d, MonitorHandle handle) {
    read_monitor(d, handle, true);
}

static bool wants_reading(const Desk *d, MonitorHandle handle) {
    return desk_monitor(d, handle) && !d->seats[handle].is_read && !d->seats[handle].is_lost;
}

// NO_MONITOR when there is none.
static MonitorHandle next_to_read(const Desk *d) {
    if (wants_reading(d, d->shown)) return d->shown;
    for (size_t i = 0; i < d->found_count; i++) {
        MonitorHandle handle = desk_handle(d, &d->found[i]);
        if (wants_reading(d, handle)) return handle;
    }
    return NO_MONITOR;
}

bool desk_read_next(Desk *d) {
    MonitorHandle next = next_to_read(d);
    if (next == NO_MONITOR) return false;
    desk_read(d, next);
    return true;
}
bool desk_is_read(const Desk *d) {
    return next_to_read(d) == NO_MONITOR;
}
