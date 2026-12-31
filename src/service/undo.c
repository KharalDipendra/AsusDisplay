// See undo.h.
#include "undo.h"

bool undo_value(const Undo *u, const Setting *s, u16 *out) {
    if (!u->is_taken || !u->takes_part[s->id]) return false;
    *out = setting_value(s, u->values.value[s->code]);
    return true;
}

// What can't be used now, or has a value that nobody knows, would come back as something else.
static bool can_be_restored(Monitor *m, const Setting *s, Reading *now) {
    if (!snapshot_covers(m, s, FOR_UNDO)) return false;
    if (!monitor_read(m, s, now, NULL) || now->lock != LOCK_NONE) return false;
    return s->kind != CHOICE || choice_with_value(s, now->value);
}

bool undo_take(Undo *u, Monitor *m, Err *err) {
    Snapshot now;
    Reading unused;
    if (!snapshot_take(m, FOR_UNDO, &now, err)) return false;
    u->values = now;
    u->is_taken = true;
    u->is_comparing = false;
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(m, id);
        u->takes_part[id] = s && codes_have(&now.has, s->code) && can_be_restored(m, s, &unused);
    }
    return true;
}

void undo_take_setting(Undo *u, Monitor *m, const Setting *s) {
    Reading now;
    if (!u->is_taken || !monitor_supported(m, s->id) || !can_be_restored(m, s, &now)) return;
    snapshot_put_setting(&u->values, s, now.raw.current);
    u->takes_part[s->id] = true;
}
