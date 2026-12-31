#include "reading.h"
#include "codes.h"
#include <stdio.h>

// ---- locks

static bool is_not_now(const Setting *s, u16 raw) {
    bool low = s->mask & 0x00FF && (raw & 0xFF) == VCP_NOT_NOW;
    bool high = s->mask & 0xFF00 && raw >> 8 == VCP_NOT_NOW;
    return low || high;
}

static bool slider_is_locked(const Setting *s, Vcp raw) {
    if (s->flags & SHARES_CODE) {
        u16 max = setting_value(s, raw.max);
        return !max || max == VCP_NOT_NOW || is_not_now(s, raw.current)
               || (raw.current == VCP_NOT_NOW && raw.max == VCP_NOT_NOW);
    }
    // With a higher maximum, 254 is a position like any other.
    if (raw.max > VCP_NOT_NOW) return false;
    return is_not_now(s, raw.current) || is_not_now(s, raw.max) || (!raw.max && s->code != VCP_HUE);
}

static bool gamma_is_locked(Vcp raw) {
    int high = raw.current >> 8, low = raw.current & 0xFF;
    int max_high = raw.max >> 8, max_low = raw.max & 0xFF;
    if (!raw.max || high == VCP_NOT_NOW || max_high == VCP_NOT_NOW) return true;
    // Some answer in the low byte alone.
    return !high && !max_high && (low == VCP_NOT_NOW || max_low == VCP_NOT_NOW);
}

static bool choice_is_locked(const Setting *s, Vcp raw) {
    if (s->flags & SHARES_CODE) {
        if (is_not_now(s, raw.current)) return true;
        return raw.current == VCP_NOT_NOW && raw.max == VCP_NOT_NOW
               && !choice_with_value(s, setting_value(s, raw.current));
    }
    if (s->id == SETTING_HDR)
        return is_not_now(s, raw.current) || !raw.max || (is_not_now(s, raw.max) && !raw.current);
    if (s->id == SETTING_GAMMA) return gamma_is_locked(raw);
    if (setting_is(s->id, MAX_IS_NOISE)) return is_not_now(s, raw.current);
    return is_not_now(s, raw.current) || is_not_now(s, raw.max);
}

static Lock lock_in(const Setting *s, Vcp raw) {
    bool locked = s->kind == SLIDER   ? slider_is_locked(s, raw)
                  : s->kind == CHOICE ? choice_is_locked(s, raw)
                                      : false;
    if (!locked) return LOCK_NONE;
    return setting_group(s->id) <= GROUP_GAMEPLUS ? LOCK_BY_MODE : LOCK_UNEXPLAINED;
}

Reading reading_from(const Setting *s, Vcp raw) {
    Reading r = {.raw = raw, .lock = lock_in(s, raw)};
    r.value = setting_value(s, raw.current);
    r.max = setting_value(s, raw.max);
    // Hue is the one slider that some monitors give no maximum for.
    if (s->code == VCP_HUE && !r.max) r.max = 100;
    if (s->id == SETTING_USAGE_TIME) r.scale.unit = UNIT_HOURS;
    return r;
}

// ---- text

#define SAY(...) snprintf(out, READING_TEXT, __VA_ARGS__)

static void nits_text(const Reading *r, char out[READING_TEXT]) {
    u32 lowest = r->scale.lowest_nits, coarse = MAX(lowest, r->scale.coarse_nits);
    u32 step = r->value, fine_steps = coarse - lowest + 1;
    if (r->max && step >= r->max) {
        SAY("Max (step %u / %u)", step, r->max);
        return;
    }
    u32 nits = step <= 1            ? lowest
               : step <= fine_steps ? lowest + step - 1
                                    : coarse + (step - fine_steps) * 10;
    SAY("%u nits (step %u / %u)", nits, step, r->max);
}

static void slider_text(const Reading *r, char out[READING_TEXT]) {
    u32 factor = r->scale.unit == UNIT_TIMES ? r->scale.factor : 1;
    if (r->scale.unit == UNIT_NITS)
        nits_text(r, out);
    else if (r->scale.unit == UNIT_FROM_ONE)
        SAY("%u / %u", MIN(r->value + 1, 0xFFFF), MIN(r->max + 1, 0xFFFF));
    else
        SAY("%u / %u", r->value * factor, r->max * factor);
}

static void hours_text(int hours, char out[READING_TEXT]) {
    SAY(hours == 1 ? "%d hour" : "%d hours", hours);
}
static void usage_text(const Reading *r, char out[READING_TEXT]) {
    int hours = r->value / 60, minutes = r->value % 60;
    if (r->scale.unit != UNIT_MINUTES)
        hours_text(r->value, out);
    else if (!hours)
        SAY("%d min", minutes);
    else if (!minutes)
        hours_text(hours, out);
    else
        SAY("%dh %dm", hours, minutes);
}

static void info_text(const Setting *s, const Reading *r, char out[READING_TEXT]) {
    u16 max = r->raw.max;
    int low = r->value & 0xFF, degrees = orientation_degrees(r->value);
    char label[12];
    switch (s->id) {
    case SETTING_TABLE_VERSION:
        SAY("%u.%u (%s)", max >> 8, max & 0xFF, max >> 8 == 2 ? "new" : "legacy");
        break;
    case SETTING_FIRMWARE:
        firmware_label(max, label);
        SAY("%u (%s, panel %u)", max, label, low);
        break;
    case SETTING_MCU_FIRMWARE:
        if (r->value == VCP_NOT_NOW)
            SAY("none");
        else
            SAY("%u", r->value);
        break;
    case SETTING_ORIENTATION:
        SAY(degrees < 0 ? "0x%02X" : "%d°", degrees < 0 ? low : degrees);
        break;
    case SETTING_USAGE_TIME: usage_text(r, out); break;
    case SETTING_BATTERY: SAY("%u%%", r->value); break;
    default: SAY("%u", r->value);
    }
}

void reading_text(const Setting *s, const Reading *r, char out[READING_TEXT]) {
    static const char *const LOCKED[] = {
        [LOCK_BY_MODE] = "n/a in current mode",
        [LOCK_UNEXPLAINED] = "n/a",
        [LOCK_NEEDS_USER_TEMPERATURE] = "set Color Temperature to User",
        [LOCK_NEEDS_DISTANCE] = "turn on the detection distance first",
    };
    if (r->lock) {
        SAY("%s", LOCKED[r->lock]);
        return;
    }
    const Choice *choice = s->kind == CHOICE ? choice_with_value(s, r->value) : NULL;
    switch (s->kind) {
    case SLIDER: slider_text(r, out); break;
    case SWITCH: SAY(r->value ? "on" : "off"); break;
    case INFO: info_text(s, r, out); break;
    case CHOICE:
        if (choice)
            SAY("%s", choice->label);
        else
            SAY("unknown (0x%04X)", r->raw.current);
        break;
    case ACTION: SAY("%u", r->value); break;
    }
}

bool reading_is_held_back(const Reading *r) {
    return r->lock == LOCK_BY_MODE || r->lock == LOCK_UNEXPLAINED;
}

Vcp reading_numbers(const Setting *s, const Reading *r) {
    if (s->kind != SLIDER || reading_is_held_back(r)) return r->raw;
    return (Vcp){r->value, r->max};
}

// Monitors use both the standard numbers and ASUS's own.
int orientation_degrees(u16 value) {
    switch (value & 0xFF) {
    case 1:
    case 0xF1: return 0;
    case 2:
    case 0xF3: return 90;
    case 3:
    case 0xF2: return 180;
    case 4:
    case 0xF0: return 270;
    default: return -1;
    }
}

void firmware_label(u16 version, char out[12]) {
    snprintf(out, 12, "%s%03u", version <= 100 ? "MCE" : "MCM", version);
}
