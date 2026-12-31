#include "monitor.h"
#include "codes.h"
#include "base/clock.h"
#include "base/text.h"
#include <stdio.h>

// ---- opening

void monitor_open(Monitor *m, const Display *d) {
    *m = (Monitor){.edid = d->edid, .has_edid = d->has_edid};
    const char *name = d->has_edid && d->edid.has_name ? d->edid.name
                       : d->os_name                    ? d->os_name
                                                       : "unknown";
    m->id = str_dup(&m->arena, d->id);
    m->connector = str_dup(&m->arena, d->connector);
    m->model = model_from_name(str_dup(&m->arena, name));
    m->is_asus = (d->has_edid && str_eq(d->edid.manufacturer, "AUS"))
                 || m->model.line != LINE_UNKNOWN;
    registers_open(&m->registers, d->ddc);
}

void monitor_close(Monitor *m) {
    registers_close(&m->registers);
    arena_release(&m->arena);
}

void monitor_set_sleep_multiplier(Monitor *m, double multiplier) {
    ddc_set_sleep_multiplier(m->registers.ddc, multiplier);
}

void monitor_pause(const Monitor *m, u32 ms) {
    if (!m->no_pauses) sleep_ms(ms);
}

// ---- what it is

static const char *read_caps(Monitor *m, Arena *a) {
    if (!m->keep_caps) return ddc_caps(m->registers.ddc, a, &m->caps_error);
    // New firmware can come with new capabilities.
    Vcp firmware;
    bool has_firmware = register_known(&m->registers, VCP_FIRMWARE, &firmware)
                        || register_read(&m->registers, VCP_FIRMWARE, &firmware, NULL);
    const u16 *version = has_firmware ? &firmware.max : NULL;
    const char *serial = m->edid.has_serial ? m->edid.serial : NULL;
    const char *key = caps_cache_key(a, m->model.name, serial);
    const char *raw = key ? caps_cache_load(a, key, version) : NULL;
    if (raw) return raw;
    raw = ddc_caps(m->registers.ddc, a, &m->caps_error);
    if (raw && key) caps_cache_save(key, raw, version);
    return raw;
}

const Caps *monitor_caps(Monitor *m, Err *err) {
    if (!m->caps_asked) {
        Arena t = {0};
        const char *raw = read_caps(m, &t);
        if (!raw) raw = caps_fallback(m->model.name);
        if (raw) m->caps = caps_parse(&m->arena, str_dup(&m->arena, raw));
        m->has_caps = raw;
        m->caps_asked = true;
        arena_release(&t);
    }
    if (m->has_caps) return &m->caps;
    fail(err, "%s", m->caps_error.msg);
    return NULL;
}

static bool has_displaywidget_modes(Monitor *m) {
    size_t count = 0;
    const Caps *caps = monitor_caps(m, NULL);
    const u16 *modes = caps ? caps_values(caps, VCP_MODE, &count) : NULL;
    return rules_are_displaywidget_modes(modes, count);
}

// Finds out which codes the monitor speaks. The version answers most of it. Where that is no
// ASUS answer, a gaming monitor may still be one with the DisplayWidget layout, whose code for
// Shadow Boost it is.
Layout monitor_layout(Monitor *m) {
    if (m->layout) return m->layout;
    Vcp version;
    m->layout = LAYOUT_LEGACY;
    if (register_look(&m->registers, VCP_VERSION, &version, NULL)) {
        m->speaks_asus = rules_is_asus_vendor(version.current);
        bool may_be_older = !m->speaks_asus && m->model.line == LINE_GAMING && m->has_edid
                            && str_eq(m->edid.manufacturer, "AUS");
        if (may_be_older && has_displaywidget_modes(m))
            m->layout = LAYOUT_DISPLAYWIDGET;
        else
            codes_add(&m->registers.fixed, VCP_VERSION);
        if (m->layout == LAYOUT_LEGACY && version.max >> 8 == 2) m->layout = LAYOUT_NEW;
    }
    catalog_settings(&m->model, m->layout, m->settings);
    return m->layout;
}

bool monitor_firmware(Monitor *m, Firmware *out, Err *err) {
    Vcp v;
    *out = (Firmware){0};
    if (!register_read(&m->registers, VCP_FIRMWARE, &v, NULL))
        return fail(err, "couldn't read firmware version from %s", m->model.name);
    out->version = v.max;
    if (m->model.is_self_calibrating && !m->model.is_dock
        && register_read(&m->registers, VCP_MCU_FIRMWARE, &v, NULL) && v.current != VCP_NOT_NOW)
        out->calibration = v.current;
    return true;
}

// ---- which settings it has

const Setting *monitor_setting(Monitor *m, SettingId id) {
    monitor_layout(m);
    return id < SETTING_COUNT ? m->settings[id] : NULL;
}

static bool lists_any(const Caps *caps, u8 code, const u16 values[4]) {
    for (size_t i = 0; i < 4 && values[i]; i++)
        if (caps_value(caps, code, values[i])) return true;
    return false;
}

Lack monitor_lack(Monitor *m, const Setting *s) {
    Layout layout = monitor_layout(m);
    if (code_is_private(s->code) && !m->speaks_asus && layout != LAYOUT_DISPLAYWIDGET)
        return LACK_NOT_ASUS;
    if (s->flags & NOT_ON_OLED && m->model.is_oled) return LACK_NOT_ON_OLED;
    const Caps *caps = monitor_caps(m, NULL);
    // Without capabilities, trying is the only way to know.
    if (!caps) return LACK_NOTHING;
    if (!caps_has(caps, s->code)) return LACK_CODE;
    size_t count;
    const u16 *values = caps_values(caps, s->code, &count);
    // The one value listed for a code of switches has the bits of those that there are.
    if (s->kind == SWITCH && count == 1 && !(values[0] & s->mask)) return LACK_SWITCH;
    if (s->need[0] && !lists_any(caps, s->code, s->need)) return LACK_VALUE;
    if (lists_any(caps, s->code, s->avoid)) return LACK_MARKED;
    return LACK_NOTHING;
}

void lack_text(Lack lack, const Setting *s, char out[LACK_TEXT]) {
    static const char *const TEXTS[] = {
        [LACK_NOTHING] = "",
        [LACK_NOT_ASUS] = "ASUS-only setting; this isn't an ASUS monitor",
        [LACK_NOT_ON_OLED] = "not used on OLED panels",
        [LACK_CODE] = "not advertised",
        [LACK_SWITCH] = "not in the monitor's toggle set",
        [LACK_VALUE] = "not available on this monitor",
        [LACK_MARKED] = "marked not available",
    };
    if (lack == LACK_CODE)
        snprintf(out, LACK_TEXT, "%s (VCP 0x%02X)", TEXTS[lack], s->code);
    else
        snprintf(out, LACK_TEXT, "%s", TEXTS[lack]);
}

const Setting *monitor_supported(Monitor *m, SettingId id) {
    const Setting *s = monitor_setting(m, id);
    return s && monitor_lack(m, s) == LACK_NOTHING ? s : NULL;
}

void monitor_offered(Monitor *m, const Setting *s, u64 out[2]) {
    size_t count = 0;
    const Caps *caps = s->choice_count ? monitor_caps(m, NULL) : NULL;
    const u16 *listed = caps ? caps_values(caps, s->code, &count) : NULL;
    out[0] = out[1] = 0;
    for (size_t i = 0; i < s->choice_count; i++) {
        u16 raw = setting_raw(s, s->choices[i].value);
        if (count && rules_lists_choice(s, m->model.line, raw, listed, count))
            out[i / 64] |= 1ull << i % 64;
    }
    if (!out[0] && !out[1]) out[0] = out[1] = ~0ull;
}

// ---- reading

void monitor_new_round(Monitor *m) {
    registers_new_round(&m->registers);
}
bool monitor_is_silent(const Monitor *m) {
    return m->registers.unanswered && !m->registers.has_answered;
}
bool monitor_read_code(Monitor *m, u8 code, Vcp *out, Err *err) {
    return register_read(&m->registers, code, out, err);
}
bool monitor_look_at_code(Monitor *m, u8 code, Vcp *out, Err *err) {
    return register_look(&m->registers, code, out, err);
}

i32 monitor_value_of_code(Monitor *m, u8 code) {
    Vcp value;
    return monitor_read_code(m, code, &value, NULL) ? value.current : UNREADABLE;
}
i32 monitor_battery(Monitor *m) {
    i32 raw = monitor_value_of_code(m, VCP_BATTERY);
    return raw != UNREADABLE && rules_is_charge((u16)raw) ? raw : UNREADABLE;
}
bool monitor_is_off(Monitor *m) {
    i32 power = monitor_value_of_code(m, VCP_POWER);
    return power != UNREADABLE && rules_is_off((u16)power);
}

bool monitor_known(const Monitor *m, const Setting *s, u16 *value) {
    Vcp raw;
    if (!register_known(&m->registers, s->code, &raw)) return false;
    *value = setting_value(s, raw.current);
    return true;
}

static bool is_crosshair_position(const Setting *s) {
    return s->id == SETTING_CROSSHAIR_X || s->id == SETTING_CROSSHAIR_Y;
}
// How far a slider really goes. The limit that the monitor gives for the crosshair can be too low,
// and its own menu may already have moved the crosshair past it.
static u16 real_max(Monitor *m, const Setting *s, const Reading *r) {
    if (!is_crosshair_position(s) || !m->settings[SETTING_CROSSHAIR]) return r->max;
    Vcp crosshair = {0};
    register_look(&m->registers, m->settings[SETTING_CROSSHAIR]->code, &crosshair, NULL);
    u32 max = r->max + (u32)rules_crosshair_extra(&m->model, crosshair.current);
    return (u16)CLAMP(max, r->value, 0xFFFF);
}

// What another setting has to say about this one.
static Lock lock_from_elsewhere(Monitor *m, const Setting *s, const Reading *r) {
    // The time until the screen turns off counts only while a detection distance is set.
    if (s->id == SETTING_PROXIMITY_TIMER)
        return r->raw.current & 0xFF ? LOCK_NONE : LOCK_NEEDS_DISTANCE;
    bool is_gain = s->id == SETTING_RED || s->id == SETTING_GREEN || s->id == SETTING_BLUE;
    if (!is_gain || m->model.line == LINE_PROART) return LOCK_NONE;
    enum { USER = 0x0B };
    Vcp temperature;
    if (!register_look(&m->registers, VCP_COLOR_TEMP, &temperature, NULL)) return LOCK_NONE;
    return (temperature.current & 0xFF) == USER ? LOCK_NONE : LOCK_NEEDS_USER_TEMPERATURE;
}

static Scale menu_scale(Monitor *m, const Setting *s, const Reading *r) {
    if (s->id == SETTING_USAGE_TIME)
        return (Scale){.unit = m->model.counts_minutes ? UNIT_MINUTES : UNIT_HOURS};
    if (s->id == SETTING_BRIGHTNESS) {
        Scale nits = {.unit = UNIT_NITS};
        const Caps *caps = m->model.line == LINE_PROART ? monitor_caps(m, NULL) : NULL;
        if (caps && caps_nits(caps, &nits.lowest_nits, &nits.coarse_nits)) return nits;
        if (m->model.is_dock) return (Scale){.unit = UNIT_FROM_ONE};
    }
    u16 step = rules_menu_step(s, m->layout, m->model.line, r->max);
    return step > 1 ? (Scale){.unit = UNIT_TIMES, .factor = step} : (Scale){0};
}

bool monitor_has_own_steps(Monitor *m, const Setting *s) {
    Unit unit = menu_scale(m, s, &(Reading){0}).unit;
    return s->kind == SLIDER && (unit == UNIT_NITS || unit == UNIT_FROM_ONE);
}

bool monitor_read(Monitor *m, const Setting *s, Reading *out, Err *err) {
    Vcp raw;
    if (s->kind == ACTION) return fail(err, "%s is write-only", setting_key(s->id));
    if (!register_look(&m->registers, s->code, &raw, err)) return false;
    *out = reading_from(s, raw);
    if (out->lock) return true;
    out->max = real_max(m, s, out);
    out->scale = menu_scale(m, s, out);
    out->lock = lock_from_elsewhere(m, s, out);
    return true;
}

// ---- writing

bool monitor_write_code(Monitor *m, u8 code, u16 value, Effect *effect, Err *err) {
    if (!effect && !m->layout) {
        // Finding out what else it changes would take more messages than the write, and nobody
        // asks.
        registers_forget_all(&m->registers);
        return register_write(&m->registers, code, value, err);
    }
    Vcp before = {.current = (u16)~value};
    register_known(&m->registers, code, &before);
    Effect e = rules_effect(monitor_layout(m), m->model.line, code, before.current, value);
    if (effect) *effect = e;
    if (!register_write(&m->registers, code, value, err)) return false;

    // What the monitor changes by itself has to be read again.
    if (e.reach == REACH_CODES) {
        for (int other = 0; other < 256; other++) {
            if (codes_have(&e.codes, (u8)other)) register_forget(&m->registers, (u8)other);
            if (codes_have(&e.doubtful, (u8)other)) register_doubt(&m->registers, (u8)other);
        }
    } else if (e.reach == REACH_PICTURE) {
        registers_forget_all(&m->registers);
        // An HLG group is not a mode yet, so the monitor will report something else.
        bool is_mode = value & 0xFF || !rules_is_hlg_preset(m->model.line, code, value | 0xFF);
        if (is_mode) register_remember(&m->registers, code, (Vcp){value, before.max});
    } else if (e.reach == REACH_EVERYTHING) {
        registers_forget_all(&m->registers);
    }
    return true;
}

bool monitor_write_mode(Monitor *m, u16 value, Effect *effect, Err *err) {
    u8 code = rules_mode_code(m->model.line);
    if (rules_is_hlg_preset(m->model.line, code, value)) {
        if (!monitor_write_code(m, code, value & 0xFF00, effect, err)) return false;
        monitor_pause(m, HLG_GROUP_MS);
    }
    return monitor_write_code(m, code, value, effect, err);
}

bool monitor_write_switches(Monitor *m, u16 on, u16 off, Effect *effect, Err *err) {
    Vcp now;
    if (effect) *effect = (Effect){0};
    if (!register_read(&m->registers, VCP_SWITCHES, &now, err)) return false;
    u16 next = (u16)((now.current & ~off) | on);
    return next == now.current || monitor_write_code(m, VCP_SWITCHES, next, effect, err);
}

// ---- one setting: the value to write

static bool slider_value(Monitor *m, const Setting *s, Edit edit, u16 *out, Err *err) {
    Vcp raw;
    // To set a number, only the limit is needed, which is the same as last time. This keeps
    // dragging a slider quick.
    bool knows_enough = edit.kind == EDIT_SET && !(s->flags & SHARES_CODE)
                        && register_known(&m->registers, s->code, &raw) && raw.max;
    if (!knows_enough && !register_read(&m->registers, s->code, &raw, err)) return false;
    Reading now = reading_from(s, raw);
    return edit_slider_value(edit, now.value, real_max(m, s, &now), out, err);
}

static bool switch_value(Monitor *m, const Setting *s, Edit edit, u16 *out, Err *err) {
    Vcp raw;
    if (!edit.force && monitor_lack(m, s))
        return fail(err, "%s does not support %s", m->model.name, setting_key(s->id));
    if (!register_read(&m->registers, s->code, &raw, err)) return false;
    *out = edit.kind == EDIT_FLIP ? !setting_value(s, raw.current) : edit.amount != 0;
    return true;
}

static bool refuse_choice(const Monitor *m, const Setting *s, u16 value, Err *err) {
    const Choice *choice = choice_with_value(s, value);
    char number[8];
    snprintf(number, sizeof number, "%u", value);
    return fail(err, "%s doesn't list %s as a value for %s. Use --force to send it anyway.",
                m->model.name, choice ? choice->name : number, setting_key(s->id));
}
static bool choice_value(Monitor *m, const Setting *s, Edit edit, u16 *out, Err *err) {
    enum { FIRST_SRGB = 3, SECOND_SRGB = 10 };
    *out = (u16)edit.amount;
    if (edit.force) return true;
    if (s->id == SETTING_HDR && !*out)
        return fail(err, "can't switch HDR off over DDC/CI; turn off HDR in your display settings");
    const Caps *caps = monitor_caps(m, NULL);
    if (!caps) return true;
    if (!caps_has(caps, s->code))
        return fail(err, "%s does not support %s", m->model.name, setting_key(s->id));
    size_t count;
    const u16 *listed = caps_values(caps, s->code, &count);
    // Some gaming monitors have a second sRGB mode in place of the first.
    if (s->id == SETTING_MODE && m->model.line == LINE_GAMING && m->layout != LAYOUT_DISPLAYWIDGET
        && *out == FIRST_SRGB && caps_value(caps, s->code, SECOND_SRGB))
        *out = SECOND_SRGB;
    if (rules_lists_choice(s, m->model.line, setting_raw(s, *out), listed, count)) return true;
    return refuse_choice(m, s, *out, err);
}

static bool value_of(Monitor *m, const Setting *s, Edit edit, u16 *out, Err *err) {
    switch (s->kind) {
    case SLIDER: return slider_value(m, s, edit, out, err);
    case SWITCH: return switch_value(m, s, edit, out, err);
    case CHOICE:
    case ACTION: return choice_value(m, s, edit, out, err);
    case INFO: break;
    }
    return false;
}

bool monitor_edit(Monitor *m, Edit edit, Effect *effect, Err *err) {
    Effect own;
    if (!effect) effect = &own;
    *effect = (Effect){0};
    const Setting *s = monitor_setting(m, edit.id);
    if (!s) return fail(err, "%s does not support %s", m->model.name, setting_key(edit.id));
    u16 value;
    if (!edit_is_allowed(s, edit.force, err) || !value_of(m, s, edit, &value, err)) return false;

    u16 raw = setting_raw(s, value);
    if (s->flags & SHARES_CODE) {
        // A switch or slider has just read the others' bits.
        Vcp now;
        if (s->kind == CHOICE ? !register_read(&m->registers, s->code, &now, err)
                              : !register_known(&m->registers, s->code, &now))
            return false;
        raw |= now.current & ~s->mask;
    }
    bool written = s->id == SETTING_MODE ? monitor_write_mode(m, raw, effect, err)
                                         : monitor_write_code(m, s->code, raw, effect, err);
    // It shares the code of the picture mode, but the monitor reports it at once.
    if (s->id == SETTING_COLOR_SPACE) effect->reports_late = false;
    if (written) monitor_pause(m, effect->rest_ms);
    return written;
}
