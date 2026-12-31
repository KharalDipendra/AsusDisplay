// Looking after the battery of a portable monitor: what is written when, and what must hold for any
// readings.
#include "check.h"
#include "monitor/battery_care.h"
#include "monitor/codes.h"
#include "base/buf.h"
#include <string.h>

static const u16 LEVELS[] = {0x0100, 0x0500, 0x0F00};
static BatteryReport report(i32 charge, i32 power_in, i32 brightness) {
    return (BatteryReport){.charge = charge,
                           .power_in = power_in,
                           .brightness = brightness,
                           .power_levels = LEVELS,
                           .power_level_count = COUNT(LEVELS)};
}

// The writes as "brightness 50, in 100, out 0"; the levels of power in hex, as in the capabilities.
static const char *step(Arena *a, const BatteryOptions *o, BatteryState *s, BatteryReport r) {
    CodeWrite writes[BATTERY_WRITES_MAX];
    size_t count = battery_care(o, s, &r, writes);
    Buf b = {.arena = a};
    for (size_t i = 0; i < count; i++) {
        if (i) buf_puts(&b, ", ");
        if (writes[i].code == VCP_BRIGHTNESS)
            buf_fmt(&b, "brightness %u", writes[i].value);
        else
            buf_fmt(&b, "%s %X", writes[i].code == VCP_PD_IN ? "in" : "out", writes[i].value);
    }
    return buf_str(&b);
}

enum { MAINS = -1 };
static void test_each_option(Arena *a) {
    static const BatteryOptions DIM = {.dim_when_low = true, .dim_threshold = 25};
    static const BatteryOptions PAUSE = {.pause_when_full = true};
    static const BatteryOptions SPARE = {.spare_laptop = true};
    static const BatteryOptions STOP_OUT = {.stop_power_out = true, .power_out_threshold = 20};
    static const BatteryOptions NONE = {0};
    static const struct {
        const char *why;
        const BatteryOptions *options;
        i32 charge, power_in, brightness, laptop;
        const char *writes;
    } STEPS[] = {
        {"low", &DIM, 20, 0, 80, MAINS, "brightness 50"},
        {"unreadable, so nothing changes", &DIM, UNREADABLE, 0, 50, MAINS, ""},
        {"plugged in", &DIM, 20, 0x0F00, 50, MAINS, "brightness 80"},
        {"already darker than half", &DIM, 20, 0, 40, MAINS, ""},
        {"turned off again", &NONE, 20, 0, 40, MAINS, ""},
        {"nearly full", &PAUSE, 81, 0x0F00, 80, MAINS, "in 100, in 0"},
        {"not low enough yet", &PAUSE, 75, 0, 80, MAINS, ""},
        {"low enough", &PAUSE, 70, 0, 80, MAINS, "in F00"},
        {"the laptop is low", &SPARE, 50, 0x0F00, 80, 20, "in 0"},
        {"the laptop is half full", &SPARE, 50, 0, 80, 45, "in 500"},
        {"the laptop is plugged in", &SPARE, 50, 0x0500, 80, MAINS, "in F00"},
        {"low", &STOP_OUT, 20, 0, 80, MAINS, "out 0"},
        {"a little better", &STOP_OUT, 25, 0, 80, MAINS, ""},
        {"low again too soon", &STOP_OUT, 20, 0, 80, MAINS, ""},
        {"recovered", &STOP_OUT, 26, 0, 80, MAINS, ""},
        {"low again", &STOP_OUT, 20, 0, 80, MAINS, "out 0"},
    };
    BatteryState state = BATTERY_UNTOUCHED;
    for (size_t i = 0; i < COUNT(STEPS); i++) {
        BatteryReport r = report(STEPS[i].charge, STEPS[i].power_in, STEPS[i].brightness);
        r.laptop_on_battery = STEPS[i].laptop != MAINS;
        r.laptop_charge = r.laptop_on_battery ? (u8)STEPS[i].laptop : 0;
        const char *got = step(a, STEPS[i].options, &state, r);
        if (str_eq(got, STEPS[i].writes)) continue;
        failures++;
        printf("%s: got '%s', want '%s'\n", STEPS[i].why, got, STEPS[i].writes);
    }
}

// Turning an option off always lets go of what it changed, and the power input never gets orders
// that contradict each other.
static void test_random_readings(Arena *a) {
    static const i32 POWER_IN[] = {UNREADABLE, 0, 0x0100, 0x0500, 0x0F00};
    BatteryState s = BATTERY_UNTOUCHED;
    for (int i = 0; i < 20000; i++) {
        BatteryOptions o = {.dim_when_low = random_below(3),
                            .pause_when_full = random_below(3),
                            .spare_laptop = random_below(2),
                            .stop_power_out = random_below(2),
                            .dim_threshold = (u8)random_below(256),
                            .power_out_threshold = (u8)random_below(256)};
        BatteryReport r = report((i32)random_below(102) - 1, POWER_IN[random_below(5)],
                                 (i32)random_below(102) - 1);
        r.laptop_on_battery = random_below(2);
        r.laptop_charge = (u8)random_below(101);
        const char *done = step(a, &o, &s, r);
        const char *first = strstr(done, "in "), *second = first ? strstr(first + 1, "in ") : NULL;
        bool lets_go = (o.dim_when_low || (!s.is_dimmed && s.old_brightness == UNREADABLE))
                       && (o.pause_when_full || (!s.is_paused && s.old_power_in == UNREADABLE))
                       && (o.stop_power_out || !s.is_power_out_stopped);
        if (!lets_go || (second && !str_starts(first, "in 100, in 0"))) {
            CHECK(!"battery care keeps its promises");
            return;
        }
    }
}

int main(void) {
    Arena a = {0};
    test_each_option(&a);
    test_random_readings(&a);
    arena_release(&a);
    return failures != 0;
}
