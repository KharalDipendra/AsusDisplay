// Finding monitors, and raw access to one: every read and write goes through monitor_get and
// monitor_set, which keep `shadow`, the last value seen for each code. A write that makes the
// monitor change other settings by itself forgets those.
#include "monitor_parts.h"
#include "base/clock.h"
#include "base/error.h"
#include "base/number.h"
#include "base/text.h"
#include <stdlib.h>
#include <string.h>

enum { UNKNOWN, YES, NO };                      // the *_state fields
enum { CACHE_EMPTY, CACHE_VALUE, CACHE_ERROR }; // ReadCache.state

// ---- finding

void monitor_init(Monitor *m, const Display *d) {
    *m = (Monitor){.ddc = d->ddc, .edid = d->edid, .has_edid = d->has_edid};
    const char *name = d->has_edid && d->edid.has_name ? d->edid.name
                       : d->os_name                    ? d->os_name
                                                       : "unknown";
    m->id = str_dup(&m->arena, d->id);
    m->connector = d->connector ? str_dup(&m->arena, d->connector) : NULL;
    m->model = str_dup(&m->arena, name);
    m->line = product_line(name);
    m->is_asus = (d->has_edid && str_eq(d->edid.manufacturer, "AUS")) || m->line != LINE_UNKNOWN;
    m->is_oled = is_oled(name);
    m->is_dock = is_dock(name);
    m->is_self_calibrating = is_self_calibrating(name);
    m->usage_in_minutes = usage_time_in_minutes(name);
}

void monitors_close(Monitor *m, size_t count) {
    for (size_t i = 0; i < count; i++) {
        ddc_close(m[i].ddc);
        arena_release(&m[i].arena);
    }
}

// A ZenScreen Duo (MQ149CD) shows up twice, once per screen, but both answer for the same settings.
static bool is_zenscreen_duo_half(Monitor *m) {
    enum { DUO_LAYOUT = 0xF2, TWO_SCREENS = 2, SAME_ON_BOTH = 0x0205 };
    Vcp v;
    if (!str_findi(m->model, "mq149cd") || !monitor_get(m, DUO_LAYOUT, &v, NULL)) return false;
    return v.current >> 8 == TWO_SCREENS && v.current != SAME_ON_BOTH
           && (v.current & 0xFF) != VCP_NOT_NOW;
}
static size_t drop_second_duo_half(Monitor *m, size_t count) {
    size_t kept = 0;
    bool seen = false;
    for (size_t i = 0; i < count; i++) {
        bool half = is_zenscreen_duo_half(&m[i]);
        if (half && seen) {
            monitors_close(&m[i], 1);
            continue;
        }
        seen |= half;
        if (kept != i) m[kept] = m[i];
        kept++;
    }
    return kept;
}

static int asus_first_then_id(const void *a, const void *b) {
    const Monitor *x = a, *y = b;
    if (x->is_asus != y->is_asus) return y->is_asus - x->is_asus;
    return str_cmpi(x->id, y->id);
}

Monitor *monitors_find(Arena *a, const DdcOptions *options, size_t *count) {
    size_t found_count;
    Display *found = ddc_find(a, options, &found_count);
    Monitor *m = NEW_ARRAY(a, Monitor, found_count + 1);
    for (size_t i = 0; i < found_count; i++) {
        monitor_init(&m[i], &found[i]);
        m[i].use_cache = !options->no_cache;
    }
    *count = drop_second_duo_half(m, found_count);
    qsort(m, *count, sizeof *m, asus_first_then_id);
    return m;
}

static bool is_called(const Monitor *m, const char *name) {
    return str_findi(m->model, name) || str_eqi(m->id, name)
           || (m->connector && str_eqi(m->connector, name))
           || (m->edid.has_serial && str_eqi(m->edid.serial, name));
}

bool monitors_select(Arena *a, const Monitor *m, size_t count, const char *selector,
                     size_t **picked, size_t *picked_count, Err *err) {
    size_t *list = *picked = NEW_ARRAY(a, size_t, count + 1);
    *picked_count = 0;
    if (!count) return fail(err, "no DDC/CI monitors found");
    if (!selector) return *picked_count = 1, true;
    const char *name = str_trim(a, selector);
    if (!*name) return fail(err, "monitor selector cannot be empty");

    i64 index;
    if (strspn(name, "0123456789") == strlen(name) && parse_number(name, &index)) {
        if ((u64)index >= count) return fail(err, "no monitor %lld, see 'list'", (long long)index);
        list[(*picked_count)++] = (size_t)index;
        return true;
    }
    bool all = str_eqi(name, "all");
    for (size_t i = 0; i < count; i++) {
        if (all || is_called(&m[i], name)) list[(*picked_count)++] = i;
    }
    return *picked_count || fail(err, "no monitor matches '%s', see 'list'", name);
}

// ---- raw access

void monitor_pause(const Monitor *m, u32 ms) {
    if (!m->skip_sleeps) sleep_ms(ms);
}
bool monitor_known(const Monitor *m, u8 code) {
    return codes_have(m->known, code);
}
bool monitor_known_as(const Monitor *m, u8 code, u16 value) {
    return monitor_known(m, code) && m->shadow[code].current == value;
}
static void remember(Monitor *m, u8 code, Vcp v) {
    m->shadow[code] = v;
    codes_add(m->known, code);
}
static void forget(Monitor *m, u8 code) {
    codes_drop(m->known, code);
}

bool monitor_get(Monitor *m, u8 code, Vcp *out, Err *err) {
    if (!ddc_get(m->ddc, code, out, err)) return false;
    remember(m, code, *out);
    if (code == VCP_VERSION && m->version_state == UNKNOWN) {
        m->version = *out;
        m->version_state = YES;
    }
    return true;
}

static bool is_factory_reset(u8 code) {
    return code == VCP_RESET_ALL || code == VCP_RESET_LUMINANCE || code == VCP_RESET_GEOMETRY
           || code == VCP_RESET_COLOR || code == VCP_RESET_TV;
}

// The two ProArt presets for HDR HLG are variants of a group, written with 00 in the low byte, that
// has to be chosen first.
static bool is_hlg_preset(u16 value) {
    return value == 0x11FF || value == 0x12FF;
}
static bool is_proart_preset(const Monitor *m, u8 code) {
    return code == VCP_PROART_PRESET && m->line == LINE_PROART;
}

bool monitor_set(Monitor *m, u8 code, u16 value, Err *err) {
    if (!ddc_set(m->ddc, code, value, err)) return false;
    Vcp now = {value, monitor_known(m, code) ? m->shadow[code].max : 0};
    bool is_mode = code == VCP_MODE || is_proart_preset(m, code);
    // On the old layout the code of Reset Mode is the crosshair.
    if (is_mode || is_factory_reset(code) || (code == VCP_RESET_MODE && !monitor_old_layout(m))) {
        memset(m->known, 0, sizeof m->known);
        bool is_group = is_proart_preset(m, code) && !(value & 0xFF) && is_hlg_preset(value | 0xFF);
        if (is_mode && !is_group) remember(m, code, now);
        return true;
    }
    remember(m, code, now);
    switch (code) {
    case VCP_BLUE_LIGHT:
    case VCP_OLD_BLUE_LIGHT:
        forget(m, VCP_BRIGHTNESS);
        forget(m, VCP_BLUE_GAIN);
        break;
    case VCP_COLOR_TEMP:
        forget(m, VCP_RED_GAIN);
        forget(m, VCP_GREEN_GAIN);
        forget(m, VCP_BLUE_GAIN);
        break;
    // Old layout: the crosshair, timer and FPS counter move, and so do the limits of their
    // position.
    case VCP_OLD_CROSSHAIR:
        forget(m, VCP_OLD_CROSSHAIR_X);
        forget(m, VCP_OLD_CROSSHAIR_Y);
        break;
    case VCP_OLD_TIMER:
    case VCP_OLD_FPS_COUNTER:
        forget(m, VCP_OLD_TIMER_X);
        forget(m, VCP_OLD_TIMER_Y);
        break;
    default: break;
    }
    return true;
}

bool monitor_set_mode(Monitor *m, u8 code, u16 value, Err *err) {
    if (is_proart_preset(m, code) && is_hlg_preset(value)) {
        if (!monitor_set(m, code, value & 0xFF00, err)) return false;
        monitor_pause(m, 100);
    }
    return monitor_set(m, code, value, err);
}

// The vendor byte and table version never change, so they are asked for once. On the old layout
// 0xEF is Shadow Boost, which does.
static bool get_unless_fixed(Monitor *m, u8 code, Vcp *out, Err *err) {
    if (code != VCP_VERSION || m->version_state != YES || monitor_old_layout(m))
        return monitor_get(m, code, out, err);
    *out = m->version;
    return true;
}
bool monitor_get_cached(Monitor *m, u8 code, ReadCache *cache, Vcp *out, Err *err) {
    if (!cache) return get_unless_fixed(m, code, out, err);
    if (cache->state[code] == CACHE_EMPTY) {
        Err reason;
        cache->state[code] = CACHE_VALUE;
        if (!get_unless_fixed(m, code, &cache->vcp[code], &reason)) {
            cache->state[code] = CACHE_ERROR;
            cache->error[code] = cache->arena ? str_dup(cache->arena, reason.msg) : "no answer";
        }
    }
    *out = cache->vcp[code];
    return cache->state[code] == CACHE_VALUE || fail(err, "%s", cache->error[code]);
}

// ---- what the monitor is

// The capabilities string takes seconds to read, so it is kept on disk, by model, serial number and
// firmware.
static void load_caps(Monitor *m) {
    Arena t = {0};
    Vcp fw = {0};
    const char *key = NULL, *raw = NULL;
    const u16 *version = NULL;
    if (m->use_cache) {
        if (monitor_known(m, VCP_FIRMWARE))
            version = &m->shadow[VCP_FIRMWARE].max;
        else if (monitor_get(m, VCP_FIRMWARE, &fw, NULL))
            version = &fw.max;
        key = caps_cache_key(&t, m->model, m->edid.has_serial ? m->edid.serial : NULL);
    }
    if (key) raw = caps_cache_load(&t, key, version);
    if (!raw) {
        raw = ddc_caps(m->ddc, &t, &m->caps_err);
        if (raw && key) caps_cache_save(key, raw, version);
    }
    if (!raw) raw = caps_fallback(m->model);
    m->caps_state = raw ? YES : NO;
    if (raw) m->caps = caps_parse(&m->arena, str_dup(&m->arena, raw));
    arena_release(&t);
}
const Caps *monitor_caps(Monitor *m, Err *err) {
    if (m->caps_state == UNKNOWN) load_caps(m);
    if (m->caps_state == YES) return &m->caps;
    fail(err, "%s", m->caps_err.msg);
    return NULL;
}

bool monitor_firmware(Monitor *m, u16 *version) {
    Vcp v;
    if (!monitor_get(m, VCP_FIRMWARE, &v, NULL)) return false;
    *version = v.max;
    return true;
}
bool monitor_mcu_firmware(Monitor *m, u16 *version) {
    Vcp v;
    if (m->is_dock || !monitor_get(m, VCP_MCU_FIRMWARE, &v, NULL) || !v.current
        || v.current == VCP_NOT_NOW)
        return false;
    *version = v.current;
    return true;
}

static bool has_version(Monitor *m) {
    if (m->version_state == UNKNOWN) {
        m->version_state = ddc_get(m->ddc, VCP_VERSION, &m->version, NULL) ? YES : NO;
        if (m->version_state == YES) remember(m, VCP_VERSION, m->version);
    }
    return m->version_state == YES;
}
bool monitor_new_table(Monitor *m) {
    return has_version(m) && m->version.max >> 8 == 2;
}
bool monitor_speaks_asus(Monitor *m) {
    return has_version(m) && is_asus_vendor(m->version.current);
}

// Older gaming monitors use another set of codes (see catalog_build_old). A monitor that does not
// answer 0xEF is never one of them: on a current monitor the old crosshair code is Reset Mode.
static bool find_old_layout(Monitor *m) {
    if (m->line != LINE_GAMING || !m->has_edid || !str_eq(m->edid.manufacturer, "AUS"))
        return false;
    if (!has_version(m) || is_asus_vendor(m->version.current)) return false;
    const Caps *caps = monitor_caps(m, NULL);
    size_t count = 0;
    const u16 *modes = caps ? caps_values(caps, VCP_MODE, &count) : NULL;
    return modes && has_old_layout_modes(modes, count);
}
bool monitor_old_layout(Monitor *m) {
    if (m->old_layout_state == UNKNOWN) m->old_layout_state = find_old_layout(m) ? YES : NO;
    return m->old_layout_state == YES;
}

// ---- its settings

static void sort_by_group(
    Feature *list,
    size_t count) { // an insertion sort: short list, already nearly in order, and order matters
    for (size_t i = 1; i < count; i++) {
        Feature f = list[i];
        size_t at = i;
        for (; at && group_rank(list[at - 1].group) > group_rank(f.group); at--)
            list[at] = list[at - 1];
        list[at] = f;
    }
}
static void load_catalog(Monitor *m) {
    if (m->catalog_state == YES) return;
    m->catalog_state = YES;
    if (monitor_old_layout(m))
        m->feature_count = catalog_build_old(m->model, m->features);
    else
        m->feature_count = catalog_build(m->model, monitor_new_table(m) ? TABLE_NEW : TABLE_LEGACY,
                                         m->features);
    sort_by_group(m->features, m->feature_count);
}

const Feature *monitor_feature(Monitor *m, const char *key) {
    load_catalog(m);
    for (size_t i = 0; i < m->feature_count; i++) {
        if (str_eqi(m->features[i].key, key)) return &m->features[i];
    }
    return NULL;
}

static bool lists_any(const Caps *caps, u8 code, const u16 *values, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (caps_value(caps, code, values[i])) return true;
    return false;
}
const char *monitor_unsupported(Monitor *m, const Feature *f, Arena *a) {
    if (is_private_code(f->code) && !monitor_speaks_asus(m) && !monitor_old_layout(m))
        return "ASUS-only setting; this isn't an ASUS monitor";
    if (f->hide_oled && m->is_oled) return "not used on OLED panels";
    const Caps *caps = monitor_caps(m, NULL);
    if (!caps) return NULL;
    if (!caps_has(caps, f->code))
        return a ? str_fmt(a, "not advertised (VCP 0x%02X)", f->code) : "not advertised";
    size_t count;
    const u16 *values = caps_values(caps, f->code, &count);
    if (f->kind == KIND_TOGGLE && count == 1 && !(values[0] & f->bit))
        return "not in the monitor's toggle set";
    if (f->need_count && !lists_any(caps, f->code, f->need, f->need_count))
        return "not available on this monitor";
    if (lists_any(caps, f->code, f->avoid, f->avoid_count)) return "marked not available";
    return NULL;
}

static void find_supported(Monitor *m) {
    if (m->supported_state == YES) return;
    m->supported_state = YES;
    for (size_t i = 0; i < m->feature_count; i++)
        m->supported[i] = !monitor_unsupported(m, &m->features[i], NULL);
}
size_t monitor_features(Monitor *m, bool all, const Feature *out[MAX_FEATURES]) {
    size_t count = 0;
    load_catalog(m);
    if (!all) find_supported(m);
    for (size_t i = 0; i < m->feature_count; i++) {
        if (all || m->supported[i]) out[count++] = &m->features[i];
    }
    return count;
}

// On the old layout only its own settings pass, since any other code means something else there.
static bool is_old_layout_setting(Monitor *m, u8 code) {
    load_catalog(m);
    for (size_t i = 0; i < m->feature_count; i++) {
        if (m->features[i].code == code && is_changeable(&m->features[i])) return true;
    }
    return false;
}
bool monitor_is_blocked(Monitor *m, u8 code) {
    static const u8 NEVER[] = {VCP_POWER, VCP_HDR, VCP_GAMEPLUS_POSITION, VCP_OSD_OPERATE,
                               VCP_RESET_MODE};
    if (monitor_old_layout(m)) return !is_old_layout_setting(m, code);
    return is_factory_reset(code) || memchr(NEVER, code, sizeof NEVER)
           || (code == VCP_HDR_LEGACY && !monitor_new_table(m));
}
