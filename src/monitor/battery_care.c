#include "battery_care.h"
#include "codes.h"

typedef struct {
    CodeWrite *at;
    size_t count;
} Writes;

static void write_later(Writes *w, u8 code, i32 value) {
    w->at[w->count++] = (CodeWrite){code, (u16)value};
}

static bool is_at_most(i32 charge, i32 limit) {
    return charge != UNREADABLE && charge <= limit;
}
static i32 sane_threshold(u8 percent) {
    return CLAMP(percent, 10, 60);
}

// The levels of power that the monitor can take. 0 turns the input off.
typedef struct {
    u16 lowest;
    // The lowest that is enough to run it.
    u16 middle;
    u16 highest;
} PowerLevels;

static PowerLevels power_levels(const u16 *values, size_t count) {
    enum { ANY = 0x0100, ENOUGH = 0x0500 };
    PowerLevels levels = {0};
    for (size_t i = 0; i < count; i++) {
        u16 v = values[i];
        if (v >= ANY && (!levels.lowest || v < levels.lowest)) levels.lowest = v;
        if (v >= ENOUGH && (!levels.middle || v < levels.middle)) levels.middle = v;
        levels.highest = MAX(levels.highest, v);
    }
    if (!levels.middle) levels.middle = levels.lowest;
    return levels;
}

static void care_for_brightness(const BatteryOptions *o, BatteryState *s, const BatteryReport *r,
                                Writes *out) {
    enum { HALF = 50 };
    bool is_charging = r->power_in > 0;
    bool is_low = o->dim_when_low && !is_charging
                  && is_at_most(r->charge, sane_threshold(o->dim_threshold));
    if (is_low && !s->is_dimmed) {
        s->is_dimmed = true;
        if (r->brightness > HALF) {
            s->old_brightness = r->brightness;
            write_later(out, VCP_BRIGHTNESS, HALF);
        }
        return;
    }
    // A battery that can't be read changes nothing.
    bool may_restore = !o->dim_when_low || r->charge != UNREADABLE;
    if (is_low || !s->is_dimmed || !may_restore) return;
    s->is_dimmed = false;
    if (s->old_brightness != UNREADABLE) write_later(out, VCP_BRIGHTNESS, s->old_brightness);
    s->old_brightness = UNREADABLE;
}

// Between 70 and 80 percent a battery ages least. Returns the level of power that is in effect
// afterwards.
static i32 care_for_charging(const BatteryOptions *o, BatteryState *s, const BatteryReport *r,
                             PowerLevels levels, bool spares_laptop, Writes *out) {
    enum { PAUSE_FROM = 81, RESUME_AT = 70 };
    if (s->is_paused && (!o->pause_when_full || is_at_most(r->charge, RESUME_AT))) {
        i32 level = s->old_power_in > 0 ? s->old_power_in : levels.highest;
        s->is_paused = false;
        s->old_power_in = UNREADABLE;
        // The laptop's own level follows in any case.
        if (spares_laptop || !level || r->power_in == level) return r->power_in;
        write_later(out, VCP_PD_IN, level);
        return level;
    }
    if (!o->pause_when_full || s->is_paused || r->charge < PAUSE_FROM) return r->power_in;
    s->is_paused = true;
    if (s->old_power_in == UNREADABLE) s->old_power_in = r->power_in;
    if (r->power_in == 0) return 0;
    // The monitor has to step down before it turns off.
    if (levels.lowest && r->power_in != levels.lowest) write_later(out, VCP_PD_IN, levels.lowest);
    write_later(out, VCP_PD_IN, 0);
    return 0;
}

static u16 level_for_laptop(const BatteryReport *r, PowerLevels levels) {
    bool has_own_battery = r->charge != UNREADABLE;
    if (!r->laptop_on_battery || r->laptop_charge > 50) return levels.highest;
    if (r->laptop_charge > 30) return has_own_battery ? levels.middle : levels.highest;
    return has_own_battery ? 0 : levels.middle;
}

static void care_for_power_out(const BatteryOptions *o, BatteryState *s, const BatteryReport *r,
                               Writes *out) {
    // It has to recover this far before the next stop, or the two would take turns.
    enum { RECOVERY = 5 };
    i32 threshold = sane_threshold(o->power_out_threshold);
    if (!o->stop_power_out) {
        s->is_power_out_stopped = false;
    } else if (is_at_most(r->charge, threshold) && !s->is_power_out_stopped) {
        s->is_power_out_stopped = true;
        write_later(out, VCP_PD_OUT, 0);
    } else if (r->charge > threshold + RECOVERY) {
        s->is_power_out_stopped = false;
    }
}

size_t battery_care(const BatteryOptions *options, BatteryState *state, const BatteryReport *report,
                    CodeWrite out[BATTERY_WRITES_MAX]) {
    Writes writes = {.at = out};
    PowerLevels levels = power_levels(report->power_levels, report->power_level_count);
    bool spares_laptop = options->spare_laptop && report->power_level_count;
    care_for_brightness(options, state, report, &writes);
    i32 power_in = care_for_charging(options, state, report, levels, spares_laptop, &writes);
    if (spares_laptop && !state->is_paused) {
        u16 level = level_for_laptop(report, levels);
        if (power_in != level) write_later(&writes, VCP_PD_IN, level);
    }
    care_for_power_out(options, state, report, &writes);
    return writes.count;
}
