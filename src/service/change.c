// See change.h.
#include "change.h"
#include "baseline.h"
#include "base/text.h"
#include "monitor/codes.h"

typedef struct {
    bool keep;
    // A slider too. When the app moves one, it shows the new value by itself.
    bool read_back_sliders;
    // Newer requests may make reading back useless.
    bool gives_way;
    // Say nothing when it fails.
    bool is_retry;
} How;

// ---- reading back

typedef struct {
    SettingId ids[SETTING_COUNT];
    size_t count;
} Picked;

static void pick(Picked *p, SettingId id) {
    p->ids[p->count++] = id;
}

// Everything that has a part of the code that was written, and what the monitor changes along with
// it. `written` may be one that the monitor is said not to have, or SETTING_NONE.
static Picked pick_changed(Monitor *m, SettingId written, u8 code, const Effect *effect) {
    Picked p = {.count = 0};
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(m, id);
        bool is_changed = s && (s->code == code || effect_touches(effect, s));
        if (id == written || (is_changed && s->kind != ACTION)) pick(&p, id);
    }
    return p;
}

static Picked pick_groups(Monitor *m, Group first, Group last) {
    Picked p = {.count = 0};
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(m, id);
        Group group = setting_group(id);
        if (s && s->kind != ACTION && group >= first && group <= last) pick(&p, id);
    }
    return p;
}

// The monitor takes a moment to switch, and until then it reports the old mode with the old values.
// After that it reports either the new one or, for good, something else. False when a newer request
// makes the answer useless.
static bool wait_for_mode(Monitor *m, MonitorHandle handle, const Setting *mode, u16 wanted,
                          bool gives_way) {
    enum { ATTEMPTS = 7, PAUSE_MS = 100 };
    for (int attempt = 1;; attempt++) {
        Reading now;
        if (gives_way && request_waits_to_interrupt(handle)) return false;
        monitor_new_round(m);
        if (monitor_read(m, mode, &now, NULL) && now.value == wanted) return true;
        if (attempt == ATTEMPTS) return true;
        monitor_pause(m, PAUSE_MS);
    }
}

static Published publish(Desk *d, MonitorHandle handle, const Picked *p, PublishOptions options) {
    return desk_publish_with(d, handle, p->ids, p->count, options);
}

// The page that people look at comes first.
static void read_back_mode(Desk *d, MonitorHandle handle, const Setting *mode,
                           PublishOptions options) {
    Monitor *m = desk_monitor(d, handle);
    Seat *seat = &d->seats[handle];
    Picked picture = pick_groups(m, GROUP_PICTURE, GROUP_PICTURE);
    Picked rest = pick_groups(m, GROUP_COLOR, GROUP_GAMING);
    // Until they were read below. change_read_rest() goes on when this gives way.
    desk_note_outdated(d, handle, picture.ids, picture.count);
    desk_note_outdated(d, handle, rest.ids, rest.count);
    if (seat->awaits_mode && !wait_for_mode(m, handle, mode, seat->mode_to_come, options.gives_way))
        return;
    seat->awaits_mode = false;
    options.is_new_mode = true;
    if (publish(d, handle, &picture, options) == PUBLISHED_NOT_WANTED) return;
    options.is_new_mode = false;
    publish(d, handle, &rest, options);
}

static Picked pick_outdated(const Seat *seat) {
    Picked p = {.count = 0};
    for (SettingId id = 0; id < SETTING_COUNT; id++)
        if (seat->is_outdated[id]) pick(&p, id);
    return p;
}

bool change_read_rest(Desk *d) {
    PublishOptions options = {.gives_way = true};
    for (MonitorHandle h = 0; h < (MonitorHandle)d->seat_count; h++) {
        const Seat *seat = &d->seats[h];
        Picked rest = pick_outdated(seat);
        // Otherwise the desk reads all of it when the time comes.
        if (!rest.count || !seat->monitor || !seat->is_read || seat->is_lost) continue;
        const Setting *mode = monitor_supported(seat->monitor, SETTING_MODE);
        if (mode && seat->is_outdated[SETTING_MODE])
            read_back_mode(d, h, mode, options);
        else
            publish(d, h, &rest, options);
        return true;
    }
    return false;
}

static bool nothing_to_read_back(Monitor *m, const Setting *s, const Effect *effect, How how) {
    if (effect->reach != REACH_ITSELF) return false;
    if (s->kind == SLIDER) return !how.read_back_sliders && !monitor_has_own_steps(m, s);
    return s->kind == ACTION;
}

static void read_all_back(Desk *d, MonitorHandle handle, bool keep) {
    if (keep)
        desk_read_and_keep(d, handle);
    else
        desk_read(d, handle);
}

static void read_back(Desk *d, MonitorHandle handle, const Setting *s, const Effect *effect,
                      How how) {
    Monitor *m = desk_monitor(d, handle);
    if (nothing_to_read_back(m, s, effect, how)) return;
    monitor_pause(m, effect->settle_ms);
    Kept kept = {s->id, effect};
    PublishOptions options = {.kept = how.keep ? &kept : NULL, .gives_way = how.gives_way};
    if (effect->reach == REACH_EVERYTHING) {
        read_all_back(d, handle, how.keep);
    } else if (effect->reports_late) {
        Seat *seat = &d->seats[handle];
        seat->awaits_mode = monitor_known(m, s, &seat->mode_to_come);
        read_back_mode(d, handle, s, options);
    } else {
        Picked changed = pick_changed(m, s->id, s->code, effect);
        publish(d, handle, &changed, options);
    }
}

static bool is_off(Monitor *m, const Setting *s) {
    Reading now;
    return monitor_read(m, s, &now, NULL) && !now.value;
}

// The value that was written is still known at the start.
static void follow_up(Desk *d, MonitorHandle handle, const Setting *s, const Effect *effect,
                      How how) {
    u16 written;
    Monitor *m = desk_monitor(d, handle);
    const char *refusal = monitor_known(m, s, &written) && written ? rules_refusal(s->id) : NULL;
    read_back(d, handle, s, effect, how);
    // Reading back may have ended in looking for the monitors anew.
    m = desk_monitor(d, handle);
    if (!m) return;
    if (refusal && is_off(m, s)) event_message(true, "%s", refusal);
    // With another picture, all that the monitor has is kept, also what it did not change.
    if (how.keep && effect->reach == REACH_PICTURE) baseline_take(d, handle, NULL);
}

// ---- one setting

// The monitor, or NULL when it is gone. While it shows the saved values, the edited ones wait to be
// written back: a change belongs to those, and would be lost otherwise.
static Monitor *monitor_to_change(Desk *d, MonitorHandle handle) {
    baseline_compare(d, handle, false);
    return desk_monitor(d, handle);
}

// Shows what the monitor has instead, or that it is gone.
static void tell_failure(Desk *d, MonitorHandle handle, const Setting *s, const Err *err,
                         bool is_retry) {
    Monitor *m = desk_monitor(d, handle);
    monitor_new_round(m);
    if (desk_publish(d, handle, &s->id, 1)) {
        if (!is_retry) event_message(true, "Couldn't change %s: %s", s->label, err->msg);
        return;
    }
    if (!is_retry)
        event_message(true, "Lost connection to %s. Looking for monitors again…", m->model.name);
    desk_recover(d, handle);
}

static bool change_one(Desk *d, MonitorHandle handle, Edit edit, How how) {
    Monitor *m = monitor_to_change(d, handle);
    const Setting *s = m ? monitor_setting(m, edit.id) : NULL;
    if (!s) return false;
    Effect effect;
    Err err;
    if (!monitor_edit(m, edit, &effect, &err)) {
        tell_failure(d, handle, s, &err, how.is_retry);
        return false;
    }
    follow_up(d, handle, s, &effect, how);
    return true;
}

// The other monitors of the same model, if the user wants them alike. One bit for each handle.
static u64 linked_monitors(const Desk *d, MonitorHandle handle, SettingId id) {
    const Monitor *m = desk_monitor(d, handle);
    if (!m || !d->preferences->mode_sync || !setting_is(id, COPIED)) return 0;
    u64 linked = 0;
    for (size_t i = 0; i < d->found_count; i++) {
        const Monitor *other = &d->found[i];
        MonitorHandle h = desk_handle(d, other);
        if (other != m && h < 64 && str_eqi(other->model.name, m->model.name)) linked |= 1ull << h;
    }
    return linked;
}

static bool change_all_linked(Desk *d, MonitorHandle handle, Edit edit, How how) {
    u64 linked = linked_monitors(d, handle, edit.id);
    if (!change_one(d, handle, edit, how)) return false;
    // The app has only moved the slider of the monitor that it shows.
    How others = {.keep = how.keep, .read_back_sliders = true, .is_retry = how.is_retry};
    for (MonitorHandle h = 0; h < 64; h++)
        if (linked >> h & 1) change_one(d, h, edit, others);
    return true;
}

static How how_to_keep(Attempt attempt) {
    return (How){.keep = true, .read_back_sliders = true, .is_retry = attempt == RETRY};
}
bool change_carry_out(Desk *d, MonitorHandle handle, Edit edit, Attempt attempt) {
    return change_all_linked(d, handle, edit, how_to_keep(attempt));
}
bool change_carry_out_alone(Desk *d, MonitorHandle handle, Edit edit, Attempt attempt) {
    return change_one(d, handle, edit, how_to_keep(attempt));
}

// ---- several switches in one write

typedef struct {
    u16 on, off;
    SettingId ids[16];
    size_t count;
} Batch;

// False when this request can't be part of one.
static bool add_to_batch(Batch *b, const Desk *d, const Request *r) {
    if (r->kind != REQUEST_EDIT || r->edit.keep || b->count == COUNT(b->ids)) return false;
    Edit edit = r->edit.edit;
    const Setting *s = monitor_supported(desk_monitor(d, r->monitor), edit.id);
    if (!s || s->kind != SWITCH || s->code != VCP_SWITCHES || s->flags & ASKS_FIRST) return false;
    if (edit.kind != EDIT_SET || edit.force || linked_monitors(d, r->monitor, edit.id))
        return false;
    // The last one counts when the same switch comes twice.
    b->on = (u16)(edit.amount ? b->on | s->mask : b->on & ~s->mask);
    b->off = (u16)(edit.amount ? b->off & ~s->mask : b->off | s->mask);
    b->ids[b->count++] = edit.id;
    return true;
}

// Takes the requests that fit from the queue.
static void take_waiting_switches(Batch *b, const Desk *d, MonitorHandle handle) {
    Request next;
    while (request_peek(&next) && next.monitor == handle) {
        Batch longer = *b;
        if (!add_to_batch(&longer, d, &next)) return;
        // Only this thread takes any, but a newer one may have replaced it.
        if (!request_take_if(next.number, &next)) return;
        arena_release(&next.arena);
        *b = longer;
    }
}

static void write_batch(Desk *d, MonitorHandle handle, const Batch *b) {
    Monitor *m = monitor_to_change(d, handle);
    Effect effect;
    Err err;
    if (!m) return;
    if (!monitor_write_switches(m, b->on, b->off, &effect, &err)) {
        event_message(true, "Couldn't update toggles: %s", err.msg);
        desk_recover(d, handle);
        return;
    }
    Picked changed = pick_changed(m, SETTING_NONE, VCP_SWITCHES, &effect);
    publish(d, handle, &changed, (PublishOptions){0});
}

static void tell_done(MonitorHandle handle, SettingId id) {
    event_send((Event){.kind = EVENT_EDIT_DONE, .monitor = handle, .edit_done.id = id});
}

// False when there is just this one switch, or something else.
static bool carry_out_batch(Desk *d, const Request *r) {
    Batch b = {.count = 0};
    if (!desk_monitor(d, r->monitor) || !add_to_batch(&b, d, r)) return false;
    take_waiting_switches(&b, d, r->monitor);
    if (b.count == 1) return false;
    write_batch(d, r->monitor, &b);
    for (size_t i = 0; i < b.count; i++)
        tell_done(r->monitor, b.ids[i]);
    return true;
}

void change_carry_out_request(Desk *d, const Request *r) {
    if (carry_out_batch(d, r)) return;
    Edit edit = r->edit.edit;
    bool is_slider_move = !r->edit.keep && edit.kind == EDIT_SET;
    How how = {
        .keep = r->edit.keep,
        .read_back_sliders = !is_slider_move,
        .gives_way = is_slider_move,
    };
    change_all_linked(d, r->monitor, edit, how);
    tell_done(r->monitor, edit.id);
}

// ---- profiles and the command-line tool

bool change_apply_profile(Desk *d, MonitorHandle handle, const char *name, bool keep,
                          Attempt attempt) {
    if (!desk_monitor(d, handle)) return false;
    Arena t = {0};
    Profile p;
    Err err;
    bool is_there = profile_load(&t, name, &p, &err);
    Monitor *m = is_there ? monitor_to_change(d, handle) : NULL;
    if (m) monitor_new_round(m);
    bool ok = m && snapshot_write(m, &p.values, true, &err) >= 0;
    arena_release(&t);
    if (is_there && !m) return false;
    if (!ok) {
        if (attempt == FIRST_TRY)
            event_message(true, "Couldn't apply profile \"%s\": %s", name, err.msg);
        // Some of its values may have been written before one was refused.
        if (is_there) desk_read(d, handle);
        return false;
    }
    event_message(false, "Applied profile \"%s\"", name);
    read_all_back(d, handle, keep);
    return true;
}

void change_follow_up(Desk *d, MonitorHandle handle, SettingId id, const Effect *effect) {
    Monitor *m = desk_monitor(d, handle);
    if (!m) return;
    if (id == SETTING_NONE) {
        desk_read_and_keep(d, handle);
        return;
    }
    const Setting *s = monitor_setting(m, id);
    if (s) follow_up(d, handle, s, effect, (How){.keep = true, .read_back_sliders = true});
}
