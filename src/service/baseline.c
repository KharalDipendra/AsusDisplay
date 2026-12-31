// See baseline.h.
#include "baseline.h"

// ---- taking it

bool baseline_take(Desk *d, MonitorHandle handle, Err *err) {
    Monitor *m = desk_monitor(d, handle);
    if (!m) return fail(err, "the monitor is gone");
    if (!undo_take(&d->seats[handle].undo, m, err)) return false;
    SettingId ids[SETTING_COUNT];
    size_t count = 0;
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(m, id);
        if (s && snapshot_covers(m, s, FOR_UNDO)) ids[count++] = id;
    }
    desk_publish(d, handle, ids, count);
    desk_tell_comparing(d, handle);
    return true;
}

void baseline_keep(Desk *d, MonitorHandle handle) {
    if (!baseline_compare(d, handle, false)) return;
    Monitor *m = desk_monitor(d, handle);
    if (!m) return;
    Err err;
    monitor_new_round(m);
    if (baseline_take(d, handle, &err))
        event_message(false, "Kept current settings as baseline");
    else
        event_message(true, "Couldn't keep current settings: %s", err.msg);
}

// ---- going back to it

void baseline_restore(Desk *d, MonitorHandle handle) {
    Monitor *m = desk_monitor(d, handle);
    if (!m || !d->seats[handle].undo.is_taken) return;
    Undo *undo = &d->seats[handle].undo;
    Err err;
    undo->is_comparing = false;
    monitor_new_round(m);
    if (snapshot_write(m, &undo->values, true, &err) < 0)
        event_message(true, "Couldn't revert settings: %s", err.msg);
    else
        event_message(false, "Reverted monitor settings");
    desk_read(d, handle);
    desk_tell_comparing(d, handle);
}

void baseline_restore_all(Desk *d) {
    for (size_t i = 0; i < d->seat_count; i++) {
        const Seat *seat = &d->seats[i];
        if (!seat->monitor || !seat->undo.is_taken) continue;
        monitor_new_round(seat->monitor);
        snapshot_write(seat->monitor, &seat->undo.values, true, NULL);
    }
}

// ---- comparing with it

static bool show_saved(Undo *undo, Monitor *m, Err *err) {
    monitor_new_round(m);
    if (!snapshot_take(m, FOR_UNDO, &undo->edited, err)) return false;
    undo->is_comparing = snapshot_write(m, &undo->values, true, err) >= 0;
    // Some may have been written before one was refused.
    if (!undo->is_comparing) snapshot_write(m, &undo->edited, true, NULL);
    return undo->is_comparing;
}

// Over in any case: a monitor that refuses one of the values would never get out of it.
static bool show_edited(Undo *undo, Monitor *m, Err *err) {
    undo->is_comparing = false;
    monitor_new_round(m);
    return snapshot_write(m, &undo->edited, true, err) >= 0;
}

bool baseline_compare(Desk *d, MonitorHandle handle, bool on) {
    Monitor *m = desk_monitor(d, handle);
    if (!m || !d->seats[handle].undo.is_taken) return true;
    Undo *undo = &d->seats[handle].undo;
    if (undo->is_comparing == on) return true;
    Err err;
    bool ok = on ? show_saved(undo, m, &err) : show_edited(undo, m, &err);
    if (!ok) event_message(true, "Couldn't show %s settings: %s", on ? "saved" : "edited", err.msg);
    desk_read(d, handle);
    desk_tell_comparing(d, handle);
    return ok;
}
