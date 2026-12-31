// What happens by itself to one monitor at a time: dimming while nobody is there, turning the
// picture with the monitor, and the care for batteries.
#include "autopilot.h"
#include "monitor/codes.h"
#include "system/power.h"

static bool any_can_be_turned(const Desk *d) {
    for (size_t i = 0; i < d->found_count; i++)
        if (rules_can_be_turned(&d->found[i].model)) return true;
    return false;
}
static bool any_may_have_battery(const Desk *d) {
    for (size_t i = 0; i < d->found_count; i++)
        if (rules_may_have_battery(&d->found[i].model)) return true;
    return false;
}

// ---- dimming while nobody is there

// One that is gone keeps its note: it is still dark when it comes back.
static bool any_is_dimmed(const Autopilot *p) {
    for (size_t i = 0; i < p->note_count; i++)
        if (p->notes[i].is_dimmed && desk_monitor(p->desk, (MonitorHandle)i)) return true;
    return false;
}

static void publish_dimmed(Autopilot *p) {
    bool any = any_is_dimmed(p);
    if (any == p->idle.is_dimmed) return;
    p->idle.is_dimmed = any;
    event_send((Event){.kind = EVENT_IDLE_DIMMED, .idle_dimmed.on = any});
}

static bool set_brightness(Desk *d, MonitorHandle handle, u16 value) {
    static const SettingId BRIGHTNESS = SETTING_BRIGHTNESS;
    if (!monitor_write_code(desk_monitor(d, handle), VCP_BRIGHTNESS, value, NULL, NULL))
        return false;
    desk_publish(d, handle, &BRIGHTNESS, 1);
    return true;
}

static void dim(Autopilot *p, MonitorHandle handle, u16 level) {
    AutopilotNote *note = autopilot_note(p, handle);
    Vcp now;
    // One that did not take its brightness back yet is dark, and what it had is noted.
    if (note->is_dimmed) return;
    if (!monitor_read_code(desk_monitor(p->desk, handle), VCP_BRIGHTNESS, &now, NULL)) return;
    if (now.current <= level || !set_brightness(p->desk, handle, level)) return;
    note->is_dimmed = true;
    note->brightness_before = now.current;
}

static void dim_all(Autopilot *p) {
    u16 level = MIN(p->desk->preferences->idle_dim_level, 100);
    p->idle.is_away = true;
    for (MonitorHandle h = 0; h < (MonitorHandle)p->desk->seat_count; h++)
        if (desk_monitor(p->desk, h)) dim(p, h, level);
    publish_dimmed(p);
}

// One that does not take its brightness back stays noted, and the timer tries again. So does one
// that is gone, until it is there again.
void autopilot_undim(Autopilot *p) {
    p->idle.is_away = false;
    for (MonitorHandle h = 0; h < (MonitorHandle)p->note_count; h++) {
        AutopilotNote *note = &p->notes[h];
        if (note->is_dimmed && desk_monitor(p->desk, h))
            note->is_dimmed = !set_brightness(p->desk, h, note->brightness_before);
    }
    publish_dimmed(p);
}

bool autopilot_needs_idle(const Autopilot *p) {
    return p->desk->preferences->idle_dim_minutes || p->idle.is_dimmed || any_is_dimmed(p);
}

void autopilot_follow_idle(Autopilot *p) {
    u64 idle_ms, limit_ms = p->desk->preferences->idle_dim_minutes * 60000ull;
    if (!limit_ms || !p->desk->found_count) {
        autopilot_undim(p);
        return;
    }
    if (!idle_time_ms(p->idle.watch, &idle_ms)) return;
    if (idle_ms < limit_ms) autopilot_undim(p);
    // Not before all were read: the dim value would become what "Revert" goes back to.
    else if (!p->idle.is_away && desk_is_read(p->desk))
        dim_all(p);
}

// ---- turning the picture with the monitor

bool autopilot_needs_rotation(const Autopilot *p) {
    return p->desk->preferences->auto_rotate && any_can_be_turned(p->desk);
}

static void follow_orientation(Autopilot *p, MonitorHandle handle) {
    Monitor *m = desk_monitor(p->desk, handle);
    AutopilotNote *note = autopilot_note(p, handle);
    Vcp value;
    if (!monitor_read_code(m, VCP_ORIENTATION, &value, NULL)) return;
    int degrees = orientation_degrees(value.current);
    if (degrees < 0 || degrees == note->degrees) return;
    note->degrees = degrees;
    if (os_rotate(m->id, m->connector, (u16)degrees, NULL))
        event_message(false, "Auto-rotated display to %d°", degrees);
}

void autopilot_follow_rotation(Autopilot *p) {
    if (!p->desk->preferences->auto_rotate) return;
    for (MonitorHandle h = 0; h < (MonitorHandle)p->desk->seat_count; h++) {
        const Monitor *m = desk_monitor(p->desk, h);
        if (m && rules_can_be_turned(&m->model)) follow_orientation(p, h);
    }
}

// ---- batteries

static bool battery_care_is_wanted(const Autopilot *p) {
    const BatteryOptions *o = &p->battery.options;
    bool any = o->dim_when_low || o->pause_when_full || o->spare_laptop || o->stop_power_out;
    return any || p->battery.was_changed;
}

bool autopilot_needs_battery(const Autopilot *p) {
    return battery_care_is_wanted(p) && any_may_have_battery(p->desk);
}

// `note` has the brightness of one that is dark only because nobody is there.
static BatteryReport read_battery(Monitor *m, const AutopilotNote *note, PowerSource computer) {
    BatteryReport report = {
        .laptop_on_battery = computer.on_battery,
        .laptop_charge = computer.percent,
    };
    report.charge = monitor_battery(m);
    report.power_in = monitor_value_of_code(m, VCP_PD_IN);
    report.brightness = note->is_dimmed ? note->brightness_before
                                        : monitor_value_of_code(m, VCP_BRIGHTNESS);
    const Caps *caps = monitor_caps(m, NULL);
    if (caps) report.power_levels = caps_values(caps, VCP_PD_IN, &report.power_level_count);
    return report;
}

static void care_for_battery(Autopilot *p, MonitorHandle handle, PowerSource computer) {
    Monitor *m = desk_monitor(p->desk, handle);
    AutopilotNote *note = autopilot_note(p, handle);
    BatteryReport report = read_battery(m, note, computer);
    CodeWrite writes[BATTERY_WRITES_MAX];
    size_t count = battery_care(&p->battery.options, &note->battery, &report, writes);
    for (size_t i = 0; i < count; i++) {
        if (writes[i].code == VCP_BRIGHTNESS && note->is_dimmed)
            note->brightness_before = writes[i].value;
        else
            monitor_write_code(m, writes[i].code, writes[i].value, NULL, NULL);
    }
}

void autopilot_care_for_batteries(Autopilot *p) {
    if (!battery_care_is_wanted(p)) return;
    p->battery.was_changed = false;
    if (!any_may_have_battery(p->desk)) return;
    PowerSource computer = power_source();
    for (MonitorHandle h = 0; h < (MonitorHandle)p->desk->seat_count; h++) {
        const Monitor *m = desk_monitor(p->desk, h);
        if (m && rules_may_have_battery(&m->model)) care_for_battery(p, h, computer);
    }
}
