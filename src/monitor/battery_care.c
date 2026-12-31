#include "battery_care.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/file.h"
#include "base/number.h"
#include "base/text.h"
#ifdef _WIN32
#include <windows.h>
#endif

static const char FILE_NAME[] = "zenscreen.json";
enum { DEFAULT_THRESHOLD = 20, MIN_THRESHOLD = 10, MAX_THRESHOLD = 60 }; // percent of battery

// ---- settings file

ZenConfig zen_config_load(void) {
    Arena t = {0};
    Fields f = fields_of(load_json(&t, FILE_NAME));
    ZenConfig c = {
        .battery_mode = field_bool_or(&f, "battery_mode", false),
        .battery_threshold = (u8)field_int_or(&f, "battery_threshold", 0, UINT8_MAX,
                                              DEFAULT_THRESHOLD),
        .optimized_charging = field_bool_or(&f, "optimized_charging", false),
        .balanced_laptop_battery = field_bool_or(&f, "balanced_laptop_battery", false),
        .stop_pd_out = field_bool_or(&f, "stop_pd_out", false),
        .stop_pd_out_threshold = (u8)field_int_or(&f, "stop_pd_out_threshold", 0, UINT8_MAX,
                                                  DEFAULT_THRESHOLD),
        .auto_dim = field_bool_or(&f, "auto_dim", false),
        .reduce_refresh_on_battery = field_bool_or(&f, "reduce_refresh_on_battery", false),
    };
    arena_release(&t);
    return f.ok ? c
                : (ZenConfig){.battery_threshold = DEFAULT_THRESHOLD,
                              .stop_pd_out_threshold = DEFAULT_THRESHOLD};
}

bool zen_config_save(const ZenConfig *c, Err *err) {
    Arena t = {0};
    Json *j = json_object(&t);
    json_set(j, "battery_mode", json_new_bool(&t, c->battery_mode));
    json_set(j, "battery_threshold", json_new_int(&t, c->battery_threshold));
    json_set(j, "optimized_charging", json_new_bool(&t, c->optimized_charging));
    json_set(j, "balanced_laptop_battery", json_new_bool(&t, c->balanced_laptop_battery));
    json_set(j, "stop_pd_out", json_new_bool(&t, c->stop_pd_out));
    json_set(j, "stop_pd_out_threshold", json_new_int(&t, c->stop_pd_out_threshold));
    json_set(j, "auto_dim", json_new_bool(&t, c->auto_dim));
    json_set(j, "reduce_refresh_on_battery", json_new_bool(&t, c->reduce_refresh_on_battery));
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}

// ---- power of the computer

#ifdef _WIN32
HostPower host_power(void) {
    SYSTEM_POWER_STATUS s;
    if (!GetSystemPowerStatus(&s)) return (HostPower){.on_ac = true};
    bool known = s.BatteryLifePercent <= 100; // 255 when there is no battery
    return (HostPower){.on_ac = s.ACLineStatus == 1,
                       .has_battery = known,
                       .percent = known ? s.BatteryLifePercent : 0};
}
#else
HostPower host_power(void) {
    static const char SUPPLIES[] = "/sys/class/power_supply";
    Arena t = {0};
    HostPower power = {0};
    bool has_mains = false, mains_online = false;
    StrList names = list_dir(&t, SUPPLIES);
    for (size_t i = 0; i < names.len; i++) {
        const char *supply = path_join(&t, SUPPLIES, names.at[i]);
        const char *kind = read_text(&t, path_join(&t, supply, "type"));
        if (!kind) continue;
        i64 value;
        if (str_starts(kind, "Mains")) {
            const char *online = read_text(&t, path_join(&t, supply, "online"));
            if (!online) continue;
            has_mains = true;
            mains_online |= parse_number(online, &value) && value == 1;
        } else if (str_starts(kind, "Battery") && !power.has_battery) {
            const char *charge = read_text(&t, path_join(&t, supply, "capacity"));
            if (!charge || !parse_number(charge, &value) || value < 0 || value > UINT8_MAX)
                continue;
            power.has_battery = true;
            power.percent = (u8)MIN(value, 100);
        }
    }
    arena_release(&t);
    power.on_ac =
        !has_mains
        || mains_online; // some systems do not list the mains; nothing is held back on those
    return power;
}
#endif

// ---- battery care

typedef struct {
    ZenAction *at;
    size_t count;
} Actions;
static void act(Actions *a, ZenWhat what, u16 value) {
    a->at[a->count++] = (ZenAction){what, value};
}

static bool is_value(OptU16 o, u16 v) {
    return o.ok && o.v == v;
}
static bool at_most(OptU16 o, int limit) {
    return o.ok && o.v <= limit;
}

// The power levels the monitor offers for USB-C input. The value is in the high byte; 0 turns the
// input off.
typedef struct {
    u16 min, mid, max;
} PowerLevels; // mid is the lowest one from 0x0500
static PowerLevels power_levels(const u16 *values, size_t count) {
    PowerLevels p = {0};
    for (size_t i = 0; i < count; i++) {
        u16 v = values[i];
        if (v >= 0x0100 && (!p.min || v < p.min)) p.min = v;
        if (v >= 0x0500 && (!p.mid || v < p.mid)) p.mid = v;
        p.max = MAX(p.max, v);
    }
    if (!p.mid) p.mid = p.min;
    return p;
}

// On a low battery the screen is held at half brightness.
static void battery_mode_step(const ZenConfig *c, ZenState *s, OptU16 battery, OptU16 pd_in,
                              OptU16 brightness, Actions *out) {
    enum { DIM_LEVEL = 50 };
    bool charging = pd_in.ok && pd_in.v != 0;
    bool low = c->battery_mode && !charging
               && at_most(battery, CLAMP(c->battery_threshold, MIN_THRESHOLD, MAX_THRESHOLD));
    if (low && !s->battery_mode_active) {
        s->battery_mode_active = true;
        if (brightness.ok && brightness.v > DIM_LEVEL) {
            s->saved_brightness = brightness;
            act(out, ZEN_BRIGHTNESS, DIM_LEVEL);
        }
    } else if (!low && s->battery_mode_active
               && (!c->battery_mode || battery.ok)) { // an unreadable battery changes nothing
        s->battery_mode_active = false;
        if (s->saved_brightness.ok) act(out, ZEN_BRIGHTNESS, s->saved_brightness.v);
        s->saved_brightness = (OptU16){0};
    }
}

// Stops charging at 81% and starts again at 70%, which is easier on the battery. Returns the power
// level now in effect.
static OptU16 charging_step(const ZenConfig *c, ZenState *s, OptU16 battery, OptU16 pd_in,
                            PowerLevels levels, bool balanced, Actions *out) {
    enum { PAUSE_FROM = 81, RESUME_AT = 70 };
    if (s->charging_paused && (!c->optimized_charging || at_most(battery, RESUME_AT))) {
        u16 restore = s->saved_pd_in.ok && s->saved_pd_in.v ? s->saved_pd_in.v : levels.max;
        s->charging_paused = false;
        s->saved_pd_in = (OptU16){0};
        if (balanced || !restore || is_value(pd_in, restore)) return pd_in;
        act(out, ZEN_PD_IN, restore);
        return SOME_U16(restore);
    }
    if (c->optimized_charging && !s->charging_paused && battery.ok && battery.v >= PAUSE_FROM) {
        s->charging_paused = true;
        if (!s->saved_pd_in.ok) s->saved_pd_in = pd_in;
        if (is_value(pd_in, 0)) return pd_in;
        // The monitor has to step down before it turns off.
        if (levels.min && !is_value(pd_in, levels.min)) act(out, ZEN_PD_IN, levels.min);
        act(out, ZEN_PD_IN, 0);
        return SOME_U16(0);
    }
    return pd_in;
}

// A laptop that runs low on its own battery gives less power to the monitor.
static u16 balanced_level(HostPower host, OptU16 battery, PowerLevels levels) {
    if (host.on_ac || !host.has_battery) return levels.max;
    if (host.percent <= 30) return battery.ok ? 0 : levels.mid;
    return host.percent <= 50 && battery.ok ? levels.mid : levels.max;
}

// Below the threshold the monitor stops powering other devices. It may start again 5% above it.
static void pd_out_step(const ZenConfig *c, ZenState *s, OptU16 battery, Actions *out) {
    if (!c->stop_pd_out) {
        s->pd_out_stopped = false;
        return;
    }
    if (!battery.ok) return;
    int threshold = CLAMP(c->stop_pd_out_threshold, MIN_THRESHOLD, MAX_THRESHOLD);
    if (battery.v <= threshold && !s->pd_out_stopped) {
        s->pd_out_stopped = true;
        act(out, ZEN_PD_OUT, 0);
    } else if (battery.v > threshold + 5) {
        s->pd_out_stopped = false;
    }
}

size_t zen_battery_step(const ZenConfig *c, ZenState *s, OptU16 battery, OptU16 pd_in,
                        const u16 *pd_in_values, size_t pd_in_count, OptU16 brightness,
                        HostPower host, ZenAction out[ZEN_MAX_ACTIONS]) {
    Actions actions = {.at = out};
    PowerLevels levels = power_levels(pd_in_values, pd_in_count);
    bool balanced = c->balanced_laptop_battery && pd_in_count;
    battery_mode_step(c, s, battery, pd_in, brightness, &actions);
    pd_in = charging_step(c, s, battery, pd_in, levels, balanced, &actions);
    if (balanced && !s->charging_paused) {
        u16 wanted = balanced_level(host, battery, levels);
        if (!is_value(pd_in, wanted)) act(&actions, ZEN_PD_IN, wanted);
    }
    pd_out_step(c, s, battery, &actions);
    return actions.count;
}
