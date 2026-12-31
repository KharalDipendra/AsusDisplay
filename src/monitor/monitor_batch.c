// Several settings at once: applying a profile, undo, and the snapshots that undo and compare are
// made of.
#include "monitor_parts.h"
#include "base/error.h"
#include "base/text.h"

// ---- applying

typedef struct {
    Monitor *m;
    bool skip_unchanged, wrote_blue_light;
    int written;
    Err *err;
} Batch;

static bool put(Batch *b, u8 code, u16 value) {
    if (!monitor_set(b->m, code, value, b->err)) return false;
    b->written++;
    return true;
}

// The mode goes first and gets time to settle, because the monitor loads that mode's own values for
// everything else.
static bool put_mode(Batch *b, u8 code, u16 value) {
    Vcp now;
    bool same = monitor_known(b->m, code)
                    ? monitor_known_as(b->m, code, value)
                    : monitor_get(b->m, code, &now, NULL) && now.current == value;
    if (b->skip_unchanged && same) return true;
    if (!monitor_set_mode(b->m, code, value, b->err)) return false;
    b->written++;
    monitor_pause(b->m, same ? 150 : 1000);
    return true;
}

// The bits of the shared toggle code that belong to settings this monitor has. Pixel cleaning is
// never one: it would start a cycle.
static u16 own_toggle_bits(Monitor *m) {
    const Feature *list[MAX_FEATURES];
    size_t count = monitor_features(m, false, list);
    u16 bits = 0;
    for (size_t i = 0; i < count; i++) {
        if (list[i]->code == VCP_TOGGLES && list[i]->kind == KIND_TOGGLE && !list[i]->force)
            bits |= list[i]->bit;
    }
    return bits & ~PIXEL_CLEANING_BIT;
}
static bool put_toggles(Batch *b, u16 value) {
    u16 bits = own_toggle_bits(b->m);
    Vcp now;
    value &= ~PIXEL_CLEANING_BIT;
    if (!bits)
        return (b->skip_unchanged && monitor_known_as(b->m, VCP_TOGGLES, value))
               || put(b, VCP_TOGGLES, value);
    if (!monitor_get(b->m, VCP_TOGGLES, &now, b->err)) return false;
    value = (u16)(((now.current & ~bits) | (value & bits)) & ~PIXEL_CLEANING_BIT);
    return (b->skip_unchanged && value == now.current) || put(b, VCP_TOGGLES, value);
}

static bool put_one(Batch *b, u8 code, u16 value) {
    if (code == VCP_TOGGLES) return put_toggles(b, value);
    if (b->skip_unchanged && monitor_known_as(b->m, code, value)) return true;
    b->wrote_blue_light |= code == VCP_BLUE_LIGHT || code == VCP_OLD_BLUE_LIGHT;
    return put(b, code, value);
}

static bool put_all(Batch *b, const VcpSet *s) {
    u8 mode = b->m->line == LINE_PROART ? VCP_PROART_PRESET : VCP_MODE;
    if (set_has(s, mode) && !put_mode(b, mode, s->value[mode])) return false;
    // Colour temperature before the gains it resets, then the rest by code.
    if (set_has(s, VCP_COLOR_TEMP) && !put_one(b, VCP_COLOR_TEMP, s->value[VCP_COLOR_TEMP]))
        return false;
    for (int code = 0; code < 256; code++) {
        if (code == mode || code == VCP_COLOR_TEMP || !set_has(s, (u8)code)) continue;
        if (!put_one(b, (u8)code, s->value[code])) return false;
    }

    // The blue light filter moves brightness and the blue gain by itself, so those are written
    // again.
    bool brightness = set_has(s, VCP_BRIGHTNESS), blue = set_has(s, VCP_BLUE_GAIN);
    if (!b->wrote_blue_light || (!brightness && !blue)) return true;
    monitor_pause(b->m, 150);
    return (!brightness || put(b, VCP_BRIGHTNESS, s->value[VCP_BRIGHTNESS]))
           && (!blue || put(b, VCP_BLUE_GAIN, s->value[VCP_BLUE_GAIN]));
}

int monitor_apply(Monitor *m, const VcpSet *values, bool skip_unchanged, Err *err) {
    VcpSet s = *values;
    for (int code = 0; code < 256; code++) {
        if (set_has(&s, (u8)code) && monitor_is_blocked(m, (u8)code)) set_drop(&s, (u8)code);
    }
    Batch b = {.m = m, .skip_unchanged = skip_unchanged, .err = err};
    return put_all(&b, &s) ? b.written : -1;
}

bool monitor_write_toggles(Monitor *m, const u16 *bits, const bool *on, size_t count, Err *err) {
    Vcp now;
    if (!count) return true;
    if (!monitor_get(m, VCP_TOGGLES, &now, err)) return false;
    u16 next = now.current;
    for (size_t i = 0; i < count; i++)
        next = (u16)(on[i] ? next | bits[i] : next & ~bits[i]);
    return next == now.current || monitor_set(m, VCP_TOGGLES, next, err);
}

// ---- snapshots

// Not part of undo: what is plugged in, how the monitor's own buttons behave, and reminders. None
// of it is about the picture.
static const char *const NOT_UNDONE[] = {
    "input",
    "auto-input",
    "kvm",
    "power",
    "power-saving",
    "hdr",
    "volume",
    "mute",
    "language",
    "osd-shortcut-1",
    "osd-shortcut-2",
    "osd-timeout",
    "osd-transparency",
    "key-lock",
    "power-key-lock",
    "power-indicator",
    "pip-mode",
    "pip-source-a",
    "pip-source-b",
    "pip-mode-a",
    "pip-mode-b",
    "rest-reminder",
    "pixel-clean-reminder",
    "screen-move",
    "proximity-distance",
    "proximity-timer",
    "pd-in",
    "pd-out",
};
bool monitor_is_undoable(Monitor *m, const Feature *f) {
    for (size_t i = 0; i < COUNT(NOT_UNDONE); i++)
        if (str_eq(f->key, NOT_UNDONE[i])) return false;
    return is_changeable(f) && !monitor_is_blocked(m, f->code);
}
static bool is_comparable(Monitor *m, const Feature *f) {
    bool about_the_picture = f->code != VCP_INPUT && f->code != VCP_KVM && f->code != VCP_TOGGLES
                             && f->code != VCP_SYSTEM_SWITCHES;
    return about_the_picture && is_changeable(f) && !monitor_is_blocked(m, f->code);
}

// A code shared by several settings is left out as soon as the monitor locks one of them.
static void take_snapshot(Monitor *m, bool (*wanted)(Monitor *, const Feature *), ReadCache *cache,
                          VcpSet *out) {
    ReadCache own = {0};
    VcpSet locked = {0};
    const Feature *list[MAX_FEATURES];
    size_t count = monitor_features(m, false, list);
    *out = (VcpSet){0};
    for (size_t i = 0; i < count; i++) {
        const Feature *f = list[i];
        Vcp v;
        if (!wanted(m, f) || !monitor_get_cached(m, f->code, cache ? cache : &own, &v, NULL))
            continue;
        if (f->code == VCP_TOGGLES) {
            set_put(out, f->code, v.current & ~PIXEL_CLEANING_BIT);
        } else if (is_locked(f, v)) {
            set_put(&locked, f->code, 0);
            set_drop(out, f->code);
        } else if (!set_has(&locked, f->code)) {
            set_put(out, f->code, v.current);
        }
    }
}
void monitor_undo_snapshot(Monitor *m, ReadCache *cache, VcpSet *out) {
    take_snapshot(m, monitor_is_undoable, cache, out);
}
void monitor_compare_snapshot(Monitor *m, ReadCache *cache, VcpSet *out) {
    take_snapshot(m, is_comparable, cache, out);
}
