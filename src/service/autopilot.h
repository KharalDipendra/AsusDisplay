// What happens by itself: the schedule, the rules for programs, dimming while nobody is there,
// turning the picture with the monitor, and the care for batteries. Each decides what should be in
// effect, remembers what is, and does nothing when they are the same.
//
// The first two are in autopilot.c, the others in autopilot_monitors.c.
#pragma once
#include "desk.h"
#include "system/idle.h"

// Which rule was applied to which monitors, so that nothing is written twice.
typedef struct {
    // Something was decided since the rules were last changed.
    bool is_set;
    // No rule fitting is a decision too: `rule` is empty then.
    bool has_rule;
    char rule[80];
    // One bit for each handle.
    u64 monitors;
    // Those of them that did not take it. They are tried again, not before `retry_at` in now_ms()
    // terms, until this many answered and refused all the same: the user may have found something
    // better by then.
    u64 missing;
    int refusals;
    u64 retry_at;
} Applied;

// What autopilot remembers about one monitor.
typedef struct {
    // Last orientation seen, or -1.
    int degrees;
    bool is_dimmed;
    u16 brightness_before;
    BatteryState battery;
} AutopilotNote;

typedef struct {
    Desk *desk;
    struct {
        Schedule rules;
        Applied applied;
        // Of `rules`.
        Arena arena;
    } schedule;
    struct {
        ProgramRules rules;
        Applied applied;
        Arena arena;
    } programs;
    struct {
        IdleWatch *watch;
        // The monitors were dimmed since somebody was last there.
        bool is_away;
        // One still is, and the app knows.
        bool is_dimmed;
    } idle;
    struct {
        BatteryOptions options;
        // What was done before may have to be put back, even when all options are off now.
        bool was_changed;
    } battery;
    // By handle.
    AutopilotNote *notes;
    size_t note_count;
    // Of the notes and the idle watch.
    Arena arena;
} Autopilot;

// Loads what is saved and tells the app.
void autopilot_open(Autopilot *p, Desk *d);
// Puts back what was only for the time being.
void autopilot_close(Autopilot *p);
// To be called before anything writes to a monitor or notes what it has: a monitor that is dark
// because nobody is there would lose the change when it gets its old brightness back, or pass on
// the dim one. The timer dims again when still nobody is there.
void autopilot_undim(Autopilot *p);

// ---- requests

// The desk has new preferences already; `before` are the ones it had.
void autopilot_preferences_changed(Autopilot *p, const Preferences *before);
void autopilot_set_schedule(Autopilot *p, const Request *r);
void autopilot_set_program_rules(Autopilot *p, const Request *r);
void autopilot_set_battery_options(Autopilot *p, const Request *r);

// ---- what the timers call, and whether there is any point

bool autopilot_needs_schedule(const Autopilot *p);
bool autopilot_needs_programs(const Autopilot *p);
bool autopilot_needs_idle(const Autopilot *p);
bool autopilot_needs_rotation(const Autopilot *p);
bool autopilot_needs_battery(const Autopilot *p);
void autopilot_follow_schedule(Autopilot *p);
void autopilot_follow_programs(Autopilot *p, const RunningApps *running);
void autopilot_follow_idle(Autopilot *p);
void autopilot_follow_rotation(Autopilot *p);
void autopilot_care_for_batteries(Autopilot *p);

// ---- between the two files

// Grows with the monitors that were ever there. Good until the next call.
AutopilotNote *autopilot_note(Autopilot *p, MonitorHandle handle);
