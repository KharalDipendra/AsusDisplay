// One setting: turning the monitor's raw number into something to show, and what was typed into the
// number to send.
#include "firmware_version.h"
#include "monitor_parts.h"
#include "base/buf.h"
#include "base/error.h"
#include "base/number.h"
#include "base/text.h"
#include <stdio.h>

static bool one_of(const char *key, const char *const *list, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (str_eq(key, list[i])) return true;
    return false;
}
#define ONE_OF(key, ...)                            \
    one_of(key, (const char *const[]){__VA_ARGS__}, \
           sizeof((const char *const[]){__VA_ARGS__}) / sizeof(char *))

static bool is_crosshair_position(const Feature *f) {
    return ONE_OF(f->key, "crosshair-x", "crosshair-y");
}

// ---- reading

// Some sliders own one byte of a shared code, such as the OSD's timeout and transparency in 0xE9.
// This is that byte, shifted down.
static Vcp own_part(const Feature *f, Vcp v) {
    if (!f->packed || f->kind != KIND_CONTINUOUS) return v;
    int shift = __builtin_ctz(f->mask);
    return (Vcp){(u16)((v.current & f->mask) >> shift), (u16)((v.max & f->mask) >> shift)};
}
static u16 real_max(const Feature *f, u16 max) {
    return f->code == VCP_HUE && !max ? 100 : max;
}
static bool says_locked(const Feature *f, u16 value) {
    return (f->mask & 0x00FF && (value & 0xFF) == VCP_NOT_NOW)
           || (f->mask & 0xFF00 && value >> 8 == VCP_NOT_NOW);
}

bool is_locked(const Feature *f, Vcp v) {
    if (f->kind == KIND_TOGGLE || f->kind == KIND_INFO || f->kind == KIND_ACTION) return false;
    if (f->packed) {
        u16 max = own_part(f, v).max;
        if (f->kind == KIND_CONTINUOUS && (!max || max == VCP_NOT_NOW)) return true;
        return says_locked(f, v.current)
               || (v.current == VCP_NOT_NOW && v.max == VCP_NOT_NOW
                   && !feature_choice(f, v.current));
    }
    if (f->kind == KIND_CONTINUOUS) {
        return v.max <= VCP_NOT_NOW
               && (says_locked(f, v.current) || says_locked(f, v.max)
                   || (f->code != VCP_HUE && !v.max));
    }
    if (str_eq(f->key, "hdr"))
        return says_locked(f, v.current) || !v.max || (says_locked(f, v.max) && !v.current);
    if (f->code == VCP_GAMMA) {
        int high = v.current >> 8, low = v.current & 0xFF, max_high = v.max >> 8,
            max_low = v.max & 0xFF;
        return !v.max || high == VCP_NOT_NOW || max_high == VCP_NOT_NOW
               || (!high && !max_high && (low == VCP_NOT_NOW || max_low == VCP_NOT_NOW));
    }
    // For these the maximum says nothing.
    if (ONE_OF(f->key, "mode", "input", "language", "power", "rest-reminder",
               "pixel-clean-reminder", "screen-move"))
        return says_locked(f, v.current);
    return says_locked(f, v.current) || says_locked(f, v.max);
}

#define SAY(r, ...) snprintf((r)->text, sizeof(r)->text, __VA_ARGS__)

static void describe_info(const Feature *f, Vcp v, Reading *r) {
    int low = v.current & 0xFF;
    char text[24];
    if (f->code == VCP_VERSION) {
        SAY(r, "%u.%u (%s)", v.max >> 8, v.max & 0xFF, v.max >> 8 == 2 ? "new" : "legacy");
    } else if (f->code == VCP_FIRMWARE) {
        firmware_label(v.max, text);
        SAY(r, "%u (%s, panel %u)", v.max, text, low);
    } else if (f->code == VCP_MCU_FIRMWARE) {
        if (v.current == VCP_NOT_NOW)
            SAY(r, "none");
        else
            SAY(r, "%u", v.current);
    } else if (f->code == VCP_ORIENTATION) {
        int degrees = orientation_degrees(v.current);
        if (degrees >= 0)
            SAY(r, "%d°", degrees);
        else
            SAY(r, "0x%02X", low);
    } else if (f->code == VCP_USAGE_HOURS) {
        format_usage_time(v.current, false, text);
        SAY(r, "%s", text);
    } else {
        SAY(r, f->code == VCP_BATTERY ? "%u%%" : "%u", v.current);
    }
}
void describe(const Feature *f, Vcp v, Reading *r) {
    *r = (Reading){.current = v.current, .max = v.max, .unavailable = is_locked(f, v)};
    if (r->unavailable) {
        SAY(r, ONE_OF(f->group, "Picture", "Color", "Gaming", "GamePlus", "HDR")
                   ? "n/a in current mode"
                   : "n/a");
        return;
    }
    switch (f->kind) {
    case KIND_CONTINUOUS:
        v = own_part(f, v);
        r->current = v.current;
        r->max = f->packed ? v.max : real_max(f, v.max);
        SAY(r, "%u / %u", r->current, r->max);
        break;
    case KIND_TOGGLE:
        r->is_toggle = true;
        r->on = v.current & f->bit;
        SAY(r, r->on ? "on" : "off");
        break;
    case KIND_ENUM: {
        const Choice *c = feature_choice(f, v.current);
        r->selected = c ? c->name : NULL;
        if (c)
            copy_text(r->text, sizeof r->text, c->label);
        else
            SAY(r, "unknown (0x%04X)", v.current);
        break;
    }
    case KIND_INFO: describe_info(f, v, r); break;
    default: SAY(r, "%u", v.current);
    }
}

// The real end of a crosshair slider. The limit the monitor gives can be too low (see
// old_crosshair_extra), and its own menu may already have moved the crosshair past it. `crosshair`
// is NULL when it could not be read.
static u16 crosshair_max(const Monitor *m, Vcp position, const Vcp *crosshair) {
    u32 max = position.max + (crosshair ? old_crosshair_extra(m->model, crosshair->current) : 0u);
    return (u16)MAX(MIN(max, 0xFFFFu), position.current);
}

static void describe_brightness(Monitor *m, Vcp v, Reading *r) {
    const Caps *caps = m->line == LINE_PROART ? monitor_caps(m, NULL) : NULL;
    u16 lowest, divisor;
    char nits[24];
    if (caps && caps_nits(caps, &lowest, &divisor)) {
        step_to_nits(v.current, v.max, lowest, divisor, nits);
        SAY(r, "%s (step %u / %u)", nits, v.current, v.max);
    } else if (m->is_dock) { // docks count from 0
        SAY(r, "%u / %u", MIN(v.current + 1, 0xFFFF), MIN(v.max + 1, 0xFFFF));
    }
}
static void lock_because(Reading *r, const char *why) {
    r->unavailable = true;
    SAY(r, "%s", why);
}

bool monitor_read(Monitor *m, const Feature *f, ReadCache *cache, Reading *r, Err *err) {
    Vcp v, other;
    if (f->kind == KIND_ACTION) return fail(err, "%s is write-only", f->key);
    if (!monitor_get_cached(m, f->code, cache, &v, err)) return false;
    describe(f, v, r);
    if (r->unavailable) return true;

    if (is_crosshair_position(f)) {
        bool known = monitor_get_cached(m, VCP_OLD_CROSSHAIR, cache, &other, NULL);
        r->max = crosshair_max(m, v, known ? &other : NULL);
        SAY(r, "%u / %u", r->current, r->max);
    }
    if (f->code == VCP_USAGE_HOURS) {
        char text[24];
        format_usage_time(v.current, m->usage_in_minutes, text);
        SAY(r, "%s", text);
    } else if (f->code == VCP_BRIGHTNESS) {
        describe_brightness(m, v, r);
    }
    u16 scale = display_scale(f, m->line, monitor_new_table(m), r->max);
    if (scale > 1) SAY(r, "%u / %u", (u32)v.current * scale, (u32)r->max * scale);

    // As in the monitor's own menu, the screen-off time only counts while a detection distance is
    // set.
    if (str_eq(f->key, "proximity-timer") && !(v.current & 0xFF))
        lock_because(r, "turn on the detection distance first");
    bool is_gain = ONE_OF(f->key, "red", "green", "blue") && m->line != LINE_PROART;
    if (is_gain && monitor_get_cached(m, VCP_COLOR_TEMP, cache, &other, NULL)
        && (other.current & 0xFF) != 0x0B) {
        lock_because(r, "set Color Temperature to User");
    }
    return true;
}

// ---- writing

// "40", "+5" or "-5".
typedef struct {
    i64 number;
    int step;
} Amount;
static bool parse_amount(const Feature *f, const char *input, Amount *out, Err *err) {
    out->step = *input == '+' ? 1 : *input == '-' ? -1 : 0;
    if (parse_number(input + (out->step != 0), &out->number) && (!out->step || out->number >= 0))
        return true;
    return fail(err, "%s needs a number, got '%s'", f->key, input);
}
static bool resolve_amount(const Feature *f, Amount a, u16 current, u16 max, u16 *out, Err *err) {
    if (a.step) {
        i64 value = current + a.step * MIN(a.number, 0xFFFF);
        *out = (u16)CLAMP(value, 0, max);
        return true;
    }
    if (a.number < 0 || a.number > max) return fail(err, "%s goes from 0 to %u", f->key, max);
    *out = (u16)a.number;
    return true;
}

static bool packed_slider_value(Monitor *m, const Feature *f, const char *input, u16 *out,
                                Err *err) {
    Vcp whole;
    Amount amount;
    if (!monitor_get(m, f->code, &whole, err) || !parse_amount(f, input, &amount, err))
        return false;
    Vcp part = own_part(f, whole);
    if (!resolve_amount(f, amount, part.current, part.max, out, err)) return false;
    *out = (u16)((whole.current & ~f->mask) | (*out << __builtin_ctz(f->mask) & f->mask));
    return true;
}
static bool slider_value(Monitor *m, const Feature *f, const char *input, u16 *out, Err *err) {
    Vcp v;
    Amount amount;
    const Vcp *crosshair = NULL;
    if (is_crosshair_position(f)
        && (monitor_known(m, VCP_OLD_CROSSHAIR) || monitor_get(m, VCP_OLD_CROSSHAIR, &v, NULL))) {
        crosshair = &m->shadow[VCP_OLD_CROSSHAIR];
    }
    if (!parse_amount(f, input, &amount, err)) return false;
    // A plain number only needs the maximum, which does not have to be read again. This is what
    // keeps dragging a slider quick.
    if (!amount.step && monitor_known(m, f->code) && m->shadow[f->code].max)
        v = m->shadow[f->code];
    else if (!monitor_get(m, f->code, &v, err))
        return false;
    u16 max = is_crosshair_position(f) ? crosshair_max(m, v, crosshair) : real_max(f, v.max);
    return resolve_amount(f, amount, v.current, max, out, err);
}

static bool toggle_value(Monitor *m, const Feature *f, const char *input, u16 *out, Err *err) {
    Vcp v;
    bool on;
    if (!monitor_get(m, f->code, &v, err)) return false;
    if (str_eqi(input, "toggle"))
        on = !(v.current & f->bit);
    else if (!parse_bool(input, &on))
        return fail(err, "%s takes on, off or toggle", f->key);
    *out = (u16)(on ? v.current | f->bit : v.current & ~f->bit);
    return true;
}

static bool lists(const u16 *values, size_t count, u16 value) {
    for (size_t i = 0; i < count; i++)
        if (values[i] == value) return true;
    return false;
}
// Monitors list a choice whole, by its high byte or by its low one, depending on the setting.
bool choice_is_declared(const Feature *f, u16 value, const u16 *declared, size_t count) {
    u16 low = value & 0x00FF, group = value & 0xFF00;
    if (!count || lists(declared, count, value)) return true;
    if (str_eq(f->key, "hdr")) {
        bool has_groups = false;
        for (size_t i = 0; i < count; i++)
            has_groups |= declared[i] > 0xFF && !(declared[i] & 0xFF);
        return lists(declared, count, low)
               && (!has_groups || !group || lists(declared, count, group));
    }
    if (f->mask == 0xFF00 || is_proart_mode(f)) return lists(declared, count, value >> 8);
    return f->mask == 0x00FF && lists(declared, count, low);
}

static bool find_choice(const Feature *f, const char *input, u16 *out, Err *err) {
    for (size_t i = 0; i < f->choice_count; i++) {
        if (str_eqi(f->choices[i].name, input)) return *out = f->choices[i].raw, true;
    }
    i64 n;
    if (parse_number(input, &n) && n >= 0 && n <= 0xFFFF) {
        *out = (u16)(f->mask == 0xFF00 && n <= 0xFF ? n << 8 : n);
        return true;
    }
    Arena t = {0};
    Buf names = {.arena = &t};
    for (size_t i = 0; i < f->choice_count; i++)
        buf_fmt(&names, "%s%s", i ? ", " : "", f->choices[i].name);
    fail(err, "%s takes one of: %s", f->key, buf_str(&names));
    arena_release(&t);
    return false;
}
static bool choice_value(Monitor *m, const Feature *f, const char *input, bool force, u16 *out,
                         Err *err) {
    if (!find_choice(f, input, out, err)) return false;
    if (force) return true;
    if (str_eq(f->key, "hdr") && !*out)
        return fail(err, "can't switch HDR off over DDC/CI; turn off HDR in your display settings");
    const Caps *caps = monitor_caps(m, NULL);
    if (!caps) return true;
    if (!caps_has(caps, f->code)) return fail(err, "%s does not support %s", m->model, f->key);
    size_t count;
    const u16 *declared = caps_values(caps, f->code, &count);
    // Some gaming monitors have a second Racing mode in place of the first.
    if (m->line == LINE_GAMING && f->code == VCP_MODE && *out == 3 && lists(declared, count, 10))
        *out = 10;
    if (choice_is_declared(f, *out, declared, count)) return true;
    return fail(err, "%s doesn't list %s as a value for %s. Use --force to send it anyway.",
                m->model, input, f->key);
}
static bool write_choice(Monitor *m, const Feature *f, u16 value, Err *err) {
    if (f->packed) {
        Vcp whole;
        if (!monitor_get(m, f->code, &whole, err)) return false;
        value = (u16)((whole.current & ~f->mask) | (value & f->mask));
    }
    if (!monitor_set_mode(m, f->code, value, err)) return false;
    if (f->code == VCP_MODE || is_proart_mode(f)) monitor_pause(m, 150);
    return true;
}

static bool send_text(Monitor *m, const Feature *f, const char *input, bool force, Err *err) {
    u16 value = 0;
    switch (f->kind) {
    case KIND_CONTINUOUS:
        if (!(f->packed ? packed_slider_value : slider_value)(m, f, input, &value, err))
            return false;
        if (!monitor_set(m, f->code, value, err)) return false;
        if (str_eq(f->key, "blue-light")) monitor_pause(m, 100);
        return true;
    case KIND_TOGGLE:
        if (!force && monitor_unsupported(m, f, NULL))
            return fail(err, "%s does not support %s", m->model, f->key);
        return toggle_value(m, f, input, &value, err) && monitor_set(m, f->code, value, err);
    default: return choice_value(m, f, input, force, &value, err) && write_choice(m, f, value, err);
    }
}
bool monitor_write(Monitor *m, const Feature *f, const char *input, bool force, Err *err) {
    if (f->kind == KIND_INFO) return fail(err, "%s is read-only", f->key);
    if (f->force && !force)
        return fail(err, "%s: %s Use --force to do it anyway.", f->key,
                    f->note ? f->note : "disruptive.");
    Arena t = {0};
    bool ok = send_text(m, f, str_trim(&t, input), force, err);
    arena_release(&t);
    return ok;
}
