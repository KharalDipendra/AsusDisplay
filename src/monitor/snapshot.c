#include "snapshot.h"
#include "codes.h"

// ---- taking

bool snapshot_covers(Monitor *m, const Setting *s, SnapshotPurpose purpose) {
    if (!setting_is_changeable(s) || rules_is_off_limits(monitor_layout(m), m->settings, s->code))
        return false;
    switch (purpose) {
    case FOR_UNDO: return !setting_is(s->id, NOT_UNDONE);
    // Applying a profile must never lock the monitor's keys.
    case FOR_PROFILE: return s->code != VCP_SYSTEM_SWITCHES;
    }
    return false;
}

void snapshot_put_setting(Snapshot *s, const Setting *setting, u16 raw) {
    u16 before = codes_have(&s->has, setting->code) ? s->value[setting->code] : raw;
    u16 own = setting->flags & SHARES_CODE ? setting->mask : 0xFFFF;
    u16 value = (u16)((before & ~own) | (raw & own));
    if (setting->code == VCP_SWITCHES) value &= ~PIXEL_CLEANING_BIT;
    snapshot_put(s, setting->code, value);
}

typedef struct {
    Monitor *monitor;
    Snapshot *out;
    // Codes with a value that the monitor holds back. As a whole they can't be put back.
    CodeSet held_back;
    bool answered, failed;
    Err *err;
} Taking;

static bool ask(Taking *t, u8 code, Vcp *v) {
    bool ok = register_look(&t->monitor->registers, code, v, t->err);
    t->answered |= ok;
    t->failed |= !ok;
    return ok;
}

static void take_setting(Taking *t, const Setting *s) {
    Vcp v;
    if (!ask(t, s->code, &v)) return;
    if (s->code == VCP_SWITCHES) {
        snapshot_put(t->out, s->code, v.current & ~PIXEL_CLEANING_BIT);
    } else if (reading_from(s, v).lock) {
        codes_add(&t->held_back, s->code);
        codes_drop(&t->out->has, s->code);
    } else if (!codes_have(&t->held_back, s->code)) {
        snapshot_put(t->out, s->code, v.current);
    }
}

// Besides the picture mode.
static const u8 BASICS[] = {VCP_BRIGHTNESS, VCP_CONTRAST,   VCP_COLOR_TEMP,
                            VCP_RED_GAIN,   VCP_GREEN_GAIN, VCP_BLUE_GAIN};

bool snapshot_is_basic(ProductLine line, u8 code) {
    for (size_t i = 0; i < COUNT(BASICS); i++)
        if (code == BASICS[i]) return true;
    return code == VCP_MODE || code == rules_mode_code(line);
}

// A profile has the basic values even of monitors that do not list them.
static void take_basics(Taking *t) {
    u8 codes[COUNT(BASICS) + 1];
    size_t count = 0;
    for (; count < COUNT(BASICS); count++)
        codes[count] = BASICS[count];
    if (t->monitor->is_asus || t->monitor->speaks_asus)
        codes[count++] = rules_mode_code(t->monitor->model.line);
    for (size_t i = 0; i < count; i++) {
        Vcp v;
        if (codes_have(&t->out->has, codes[i]) || codes_have(&t->held_back, codes[i])) continue;
        if (!ask(t, codes[i], &v)) continue;
        if (v.current == VCP_NOT_NOW && v.max == VCP_NOT_NOW) continue;
        snapshot_put(t->out, codes[i], v.current);
    }
}

bool snapshot_take(Monitor *m, SnapshotPurpose purpose, Snapshot *out, Err *err) {
    *out = (Snapshot){0};
    Taking t = {.monitor = m, .out = out, .err = err};
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(m, id);
        if (s && snapshot_covers(m, s, purpose)) take_setting(&t, s);
    }
    if (purpose == FOR_PROFILE) take_basics(&t);
    return t.answered || !t.failed;
}

// ---- writing

typedef struct {
    Monitor *monitor;
    bool skip_same;
    int count;
    Err *err;
} Writing;

// Asks only where the last answer was the same: anything else has to be written anyway.
static bool has_already(Writing *w, u8 code, u16 value) {
    Registers *r = &w->monitor->registers;
    Vcp now;
    return register_known(r, code, &now) && now.current == value
           && register_look(r, code, &now, NULL) && now.current == value;
}
static bool put(Writing *w, u8 code, u16 value) {
    if (w->skip_same && has_already(w, code, value)) return true;
    if (!monitor_write_code(w->monitor, code, value, NULL, w->err)) return false;
    w->count++;
    return true;
}

static bool put_mode(Writing *w, u8 code, u16 value) {
    Monitor *m = w->monitor;
    Vcp now;
    bool same = register_look(&m->registers, code, &now, NULL) && now.current == value;
    if (same && w->skip_same) return true;
    Effect effect;
    if (!monitor_write_mode(m, value, &effect, w->err)) return false;
    w->count++;
    monitor_pause(m, same ? effect.rest_ms : MODE_CHANGE_MS);
    return true;
}

// Only the bits of settings that this monitor has. Pixel cleaning is never one of them: it would
// start.
static bool put_switches(Writing *w, u16 value) {
    u16 own = 0;
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(w->monitor, id);
        if (s && s->code == VCP_SWITCHES && setting_is_changeable(s)) own |= s->mask;
    }
    value &= ~PIXEL_CLEANING_BIT;
    own &= ~PIXEL_CLEANING_BIT;
    if (!own) return put(w, VCP_SWITCHES, value);
    Vcp now;
    if (!register_look(&w->monitor->registers, VCP_SWITCHES, &now, w->err)) return false;
    value = (u16)(((now.current & ~own) | (value & own)) & ~PIXEL_CLEANING_BIT);
    return put(w, VCP_SWITCHES, value);
}

static bool put_all(Writing *w, const Snapshot *s) {
    Monitor *m = w->monitor;
    Layout layout = monitor_layout(m);
    u8 mode = rules_mode_code(m->model.line);
    CodeSet left = s->has;
    for (int code = 0; code < 256; code++)
        if (rules_is_off_limits(layout, m->settings, (u8)code)) codes_drop(&left, (u8)code);

    // The mode brings its own values for everything else, and the colour temperature its own gains.
    if (codes_have(&left, mode) && !put_mode(w, mode, s->value[mode])) return false;
    codes_drop(&left, mode);
    if (codes_have(&left, VCP_COLOR_TEMP) && !put(w, VCP_COLOR_TEMP, s->value[VCP_COLOR_TEMP]))
        return false;
    codes_drop(&left, VCP_COLOR_TEMP);

    // The blue light filter moves the brightness and the blue gain, so it goes before them.
    u8 blue_light = layout == LAYOUT_DISPLAYWIDGET ? VCP_DW_BLUE_LIGHT : VCP_BLUE_LIGHT;
    if (codes_have(&left, blue_light)) {
        int before = w->count;
        if (!put(w, blue_light, s->value[blue_light])) return false;
        if (w->count > before) monitor_pause(m, BLUE_LIGHT_MS);
    }
    codes_drop(&left, blue_light);
    for (int code = 0; code < 256; code++) {
        if (!codes_have(&left, (u8)code)) continue;
        u16 value = s->value[code];
        if (!(code == VCP_SWITCHES ? put_switches(w, value) : put(w, (u8)code, value)))
            return false;
    }
    return true;
}

int snapshot_write(Monitor *m, const Snapshot *s, bool skip_same, Err *err) {
    Writing w = {.monitor = m, .skip_same = skip_same, .err = err};
    return put_all(&w, s) ? w.count : -1;
}
