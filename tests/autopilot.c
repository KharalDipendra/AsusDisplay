// What happens by itself: the schedule, the rules for programs, dimming, rotation and batteries.
#include "base/config.h"
#include "desk_stand_in.h"
#include "service/autopilot.h"
#include "system/power.h"

// ---- the computer

struct IdleWatch {
    char nothing;
};
static u64 idle_ms;
static PowerSource power;
static bool can_rotate = true;

IdleWatch *idle_watch_start(Arena *a) {
    return NEW(a, IdleWatch);
}
void idle_watch_stop(IdleWatch *watch) {
    (void)watch;
}
bool idle_time_ms(IdleWatch *watch, u64 *out) {
    (void)watch;
    *out = idle_ms;
    return true;
}
PowerSource power_source(void) {
    return power;
}
bool os_rotate(const char *id, const char *connector, u16 degrees, Err *err) {
    (void)connector;
    note("rotate %s %u", id, degrees);
    return can_rotate || fail(err, "no");
}

// ---- the desk

static Autopilot pilot;
static Arena arena;

#define GAMING_CAPS "(model(XG27ACDMS)vcp(10 12 AA DC(00 01 02 04 05) EF))"
#define PORTABLE_CAPS "(model(MQ16AH)vcp(10 AA D5 D8(0000 0100 0500 0F00) D9 EF))"

static void begin(void) {
    open_desk();
    add_monitor("a", "XG27ACDMS", GAMING_CAPS, "10=50/100 AA=1/4 DC=4/10 EF=177/535");
    add_monitor("b", "MQ16AH", PORTABLE_CAPS,
                "10=80/100 AA=1/4 D5=90/100 D8=0x0F00/0x0F00 D9=1/1 EF=177/535");
    autopilot_open(&pilot, &desk);
    take_notes(&arena);
}
static void end(void) {
    autopilot_close(&pilot);
    clear_desk();
}
#define EXPECT(want) CHECK_TEXT(take_notes(&arena), want)

// ---- the schedule

// One entry alone is in effect at any time of the day.
static Request schedule_of(ScheduleEntry *entry, const char *monitor) {
    return (Request){.schedule = {.enabled = true, .monitor = monitor, .at = entry, .count = 1}};
}

static void test_schedule(void) {
    ScheduleEntry night = {
        .id = "1", .name = "Night", .hour = 22, .brightness = 20, .enabled = true};
    begin();
    CHECK(!autopilot_needs_schedule(&pilot));
    Request r = schedule_of(&night, NULL);
    autopilot_set_schedule(&pilot, &r);
    CHECK(autopilot_needs_schedule(&pilot));
    EXPECT("schedule none; set alone 0 brightness 20; set alone 1 brightness 20; "
           "schedule Night (22:00); ");
    autopilot_follow_schedule(&pilot);
    EXPECT(""); // once is enough

    // One that comes back later is looked after too. The other one keeps what it has.
    unplug_last_monitor();
    autopilot_follow_schedule(&pilot);
    EXPECT("schedule Night (22:00); ");
    plug_last_monitor_in();
    autopilot_follow_schedule(&pilot);
    EXPECT("set alone 1 brightness 20; schedule Night (22:00); ");

    night.profile = "Film";
    r = schedule_of(&night, "mq16ah");
    autopilot_set_schedule(&pilot, &r);
    EXPECT("schedule none; set 1 profile Film; schedule Night (22:00); ");

    night.enabled = false;
    autopilot_set_schedule(&pilot, &r);
    EXPECT("schedule none; schedule none; ");
    end();

    begin(); // it was saved
    CHECK(pilot.schedule.rules.count == 1 && str_eq(pilot.schedule.rules.at[0].profile, "Film"));
    r = (Request){0};
    autopilot_set_schedule(&pilot, &r);
    autopilot_follow_schedule(&pilot);
    EXPECT("schedule none; ");
    end();
}

// ---- rules for programs

static RunningApps running(const char *foreground, const char *monitor) {
    RunningApps apps = {.foreground = foreground, .monitor = monitor, .processes.arena = &arena};
    if (foreground) list_push(&apps.processes, foreground);
    return apps;
}
static void follow(const char *foreground, const char *monitor) {
    RunningApps apps = running(foreground, monitor);
    autopilot_follow_programs(&pilot, &apps);
}

static void test_programs(void) {
    ProgramRule at[] = {
        {.id = "1", .name = "Game", .process = "game", .mode = 2, .enabled = true},
        {.id = "2",
         .name = "Film",
         .process = "film",
         .profile = "Film",
         .mode = KEEP_MODE,
         .monitor = "all",
         .enabled = true},
    };
    Request r = {.program_rules = {.enabled = true, .default_mode = 1, .at = at, .count = 2}};
    begin();
    follow("game", NULL);
    EXPECT(""); // not switched on yet
    autopilot_set_program_rules(&pilot, &r);
    EXPECT("rule none; ");
    CHECK(autopilot_needs_programs(&pilot));
    follow("editor", NULL);
    EXPECT("set 0 mode 1; rule none; ");
    follow("editor", NULL);
    follow(NULL, NULL);
    EXPECT("");
    follow("game", NULL);
    EXPECT("set 0 mode 2; rule Game; ");
    follow("film", NULL);
    EXPECT("set 0 profile Film; set 1 profile Film; rule Film; ");

    // The window has to be on the monitor.
    r.program_rules.only_when_on_monitor = true;
    autopilot_set_program_rules(&pilot, &r);
    take_notes(&arena);
    follow("film", "B#1");
    EXPECT("set 1 profile Film; rule Film; ");
    follow("film", "a");
    EXPECT("set 0 profile Film; rule Film; ");
    follow("game", "b");
    EXPECT("rule Game; ");
    follow("game", "a");
    EXPECT("set 0 mode 2; rule Game; ");

    r = (Request){.program_rules = {.enabled = true, .default_mode = KEEP_MODE}};
    autopilot_set_program_rules(&pilot, &r);
    follow("game", NULL);
    EXPECT("rule none; rule none; ");
    r = (Request){0};
    autopilot_set_program_rules(&pilot, &r);
    end();
}

// ---- when a monitor does not take it

// As if time had passed.
static void come_back_later(Applied *applied) {
    applied->retry_at = 0;
}

static void test_rules_after_a_failure(void) {
    ProgramRule game = {.id = "1", .name = "Game", .process = "game", .mode = 2, .enabled = true};
    ProgramRule film = {.id = "2", .name = "Film", .process = "film", .enabled = true};
    ProgramRule at[] = {game, film};
    at[1].profile = "Film";
    at[1].monitor = "all";
    at[1].mode = KEEP_MODE;
    Request r = {
        .program_rules = {.enabled = true, .default_mode = KEEP_MODE, .at = at, .count = 2}};
    begin();
    autopilot_set_program_rules(&pilot, &r);
    take_notes(&arena);
    Applied *applied = &pilot.programs.applied;

    // Only the one that missed it is asked, not at once, and only for one value while it is silent.
    wires[0].is_silent = true;
    follow("film", NULL);
    EXPECT("set 0 profile Film; set 1 profile Film; rule Film; ");
    size_t reads = wires[0].reads;
    follow("film", NULL);
    CHECK(wires[0].reads == reads);
    come_back_later(applied);
    follow("film", NULL);
    CHECK(wires[0].reads == reads + 1);
    EXPECT("");
    wires[0].is_silent = false;
    come_back_later(applied);
    follow("film", NULL);
    EXPECT("set again 0 profile Film; ");
    come_back_later(applied);
    follow("film", NULL);
    EXPECT("");

    // One that answers and refuses is not asked for ever.
    wires[0].has[VCP_MODE] = false;
    follow("game", NULL);
    CHECK(str_starts(take_notes(&arena), "set 0 mode 2; failed: "));
    int tries = 0;
    for (int i = 0; i < 20; i++) {
        come_back_later(applied);
        follow("game", NULL);
        tries += str_starts(take_notes(&arena), "set again 0 mode 2; ");
    }
    CHECK(tries == 5);

    ScheduleEntry night = {
        .id = "1", .name = "Night", .hour = 22, .brightness = 20, .enabled = true};
    wires[1].is_silent = true;
    r = schedule_of(&night, NULL);
    autopilot_set_schedule(&pilot, &r);
    take_notes(&arena);
    wires[1].is_silent = false;
    come_back_later(&pilot.schedule.applied);
    autopilot_follow_schedule(&pilot);
    EXPECT("set alone again 1 brightness 20; ");
    CHECK(value_of(1, VCP_BRIGHTNESS) == 20);

    r = (Request){0};
    autopilot_set_schedule(&pilot, &r);
    autopilot_set_program_rules(&pilot, &r);
    end();
}

// ---- dimming

static void test_idle(void) {
    begin();
    CHECK(!autopilot_needs_idle(&pilot));
    preferences.idle_dim_minutes = 1;
    preferences.idle_dim_level = 60;
    CHECK(autopilot_needs_idle(&pilot));
    idle_ms = 59999;
    autopilot_follow_idle(&pilot);
    EXPECT("");
    idle_ms = 60000;
    autopilot_follow_idle(&pilot);
    EXPECT("publish 1 brightness; dimmed on; "); // the first one is darker already
    CHECK(value_of(0, VCP_BRIGHTNESS) == 50 && value_of(1, VCP_BRIGHTNESS) == 60);
    autopilot_follow_idle(&pilot);
    EXPECT("");
    idle_ms = 0;
    autopilot_follow_idle(&pilot);
    EXPECT("publish 1 brightness; dimmed off; ");
    CHECK(value_of(1, VCP_BRIGHTNESS) == 80);

    // One that goes away meanwhile is still dark when it is back.
    preferences.idle_dim_level = 5;
    idle_ms = 60000;
    autopilot_follow_idle(&pilot);
    unplug_last_monitor();
    take_notes(&arena);
    idle_ms = 0;
    autopilot_follow_idle(&pilot);
    EXPECT("publish 0 brightness; dimmed off; ");
    autopilot_follow_idle(&pilot);
    EXPECT("");
    preferences.idle_dim_minutes = 0;
    CHECK(!autopilot_needs_idle(&pilot));
    plug_last_monitor_in();
    CHECK(autopilot_needs_idle(&pilot));
    autopilot_follow_idle(&pilot);
    EXPECT("publish 1 brightness; ");
    CHECK(value_of(1, VCP_BRIGHTNESS) == 80 && !autopilot_needs_idle(&pilot));
    preferences.idle_dim_minutes = 1;

    // Switched off, or the end of the program.
    idle_ms = 60000;
    autopilot_follow_idle(&pilot);
    CHECK(value_of(0, VCP_BRIGHTNESS) == 5);
    Preferences before = preferences;
    preferences.idle_dim_minutes = 0;
    autopilot_preferences_changed(&pilot, &before);
    CHECK(value_of(0, VCP_BRIGHTNESS) == 50 && !autopilot_needs_idle(&pilot));
    preferences.idle_dim_minutes = 1;
    autopilot_follow_idle(&pilot);
    CHECK(value_of(0, VCP_BRIGHTNESS) == 5);
    autopilot_close(&pilot);
    CHECK(value_of(0, VCP_BRIGHTNESS) == 50);
    clear_desk();
    idle_ms = 0;
}

static void test_undimming_after_a_failure(void) {
    begin();
    preferences.idle_dim_minutes = 1;
    preferences.idle_dim_level = 5;
    // What it is dimmed to must not become what "Revert" goes back to.
    seats[1].is_read = false;
    idle_ms = 60000;
    autopilot_follow_idle(&pilot);
    EXPECT("");
    seats[1].is_read = true;
    autopilot_follow_idle(&pilot);
    EXPECT("publish 0 brightness; publish 1 brightness; dimmed on; ");

    wires[0].is_silent = true;
    idle_ms = 0;
    autopilot_follow_idle(&pilot);
    EXPECT("publish 1 brightness; ");
    CHECK(value_of(1, VCP_BRIGHTNESS) == 80 && autopilot_needs_idle(&pilot));
    // Away again: the dark one keeps the brightness that it had at first.
    wires[0].is_silent = false;
    preferences.idle_dim_level = 2;
    idle_ms = 60000;
    autopilot_follow_idle(&pilot);
    EXPECT("publish 1 brightness; ");
    idle_ms = 0;
    autopilot_follow_idle(&pilot);
    EXPECT("publish 0 brightness; publish 1 brightness; dimmed off; ");
    CHECK(value_of(0, VCP_BRIGHTNESS) == 50 && value_of(1, VCP_BRIGHTNESS) == 80);
    end();
}

// A rule changes what the user comes back to, and the screens stay dark until then.
static void test_rules_while_dimmed(void) {
    ScheduleEntry night = {
        .id = "1", .name = "Night", .hour = 22, .brightness = 20, .enabled = true};
    begin();
    preferences.idle_dim_minutes = 1;
    preferences.idle_dim_level = 5;
    idle_ms = 60000;
    autopilot_follow_idle(&pilot);
    take_notes(&arena);
    Request r = schedule_of(&night, NULL);
    autopilot_set_schedule(&pilot, &r);
    EXPECT("schedule none; publish 0 brightness; publish 1 brightness; dimmed off; "
           "set alone 0 brightness 20; set alone 1 brightness 20; "
           "publish 0 brightness; publish 1 brightness; dimmed on; schedule Night (22:00); ");
    CHECK(value_of(0, VCP_BRIGHTNESS) == 5 && value_of(1, VCP_BRIGHTNESS) == 5);
    // Nor is there any light while the rule stays the same.
    autopilot_follow_schedule(&pilot);
    EXPECT("");
    idle_ms = 0;
    autopilot_follow_idle(&pilot);
    CHECK(value_of(0, VCP_BRIGHTNESS) == 20 && value_of(1, VCP_BRIGHTNESS) == 20);
    // Who is back before the timer noticed is not left in the dark.
    idle_ms = 60000;
    autopilot_follow_idle(&pilot);
    idle_ms = 0;
    night.brightness = 30;
    autopilot_set_schedule(&pilot, &r);
    CHECK(value_of(0, VCP_BRIGHTNESS) == 30 && !pilot.idle.is_dimmed);
    r = (Request){0};
    autopilot_set_schedule(&pilot, &r);
    end();
}

// The care for the battery and the dimming both put a brightness back.
static void test_low_battery_while_dimmed(void) {
    begin();
    preferences.idle_dim_minutes = 1;
    preferences.idle_dim_level = 5;
    wires[1].values[VCP_PD_IN].current = 0;
    wires[1].values[VCP_BATTERY].current = 10;
    Request r = {.battery_options = {.dim_when_low = true, .dim_threshold = 20}};
    autopilot_set_battery_options(&pilot, &r);
    CHECK(value_of(1, VCP_BRIGHTNESS) == 50);
    idle_ms = 60000;
    autopilot_follow_idle(&pilot);
    wires[1].values[VCP_BATTERY].current = 60;
    autopilot_care_for_batteries(&pilot);
    CHECK(value_of(1, VCP_BRIGHTNESS) == 5);
    idle_ms = 0;
    autopilot_follow_idle(&pilot);
    CHECK(value_of(1, VCP_BRIGHTNESS) == 80);
    r = (Request){0};
    autopilot_set_battery_options(&pilot, &r);
    end();
}

// ---- what can't be saved

// A folder is in the way of the file.
static const char *block_file(const char *name) {
    const char *file = config_path(&arena, name);
    remove_file(file);
    CHECK(make_dirs(file, NULL));
    return file;
}

// The app shows the new rules already, so it has to hear that the old ones are still in use.
static void test_rules_that_are_not_saved(void) {
    ScheduleEntry night = {
        .id = "1", .name = "Night", .hour = 22, .brightness = 20, .enabled = true};
    ProgramRule game = {.id = "1", .name = "Game", .process = "game", .mode = 2, .enabled = true};
    begin();
    Request schedule = schedule_of(&night, NULL);
    autopilot_set_schedule(&pilot, &schedule);
    Request rules = {.program_rules = {.enabled = true, .at = &game, .count = 1}};
    autopilot_set_program_rules(&pilot, &rules);
    follow("game", NULL);
    take_notes(&arena);

    const char *file = block_file("schedule.json");
    Request none = {0};
    autopilot_set_schedule(&pilot, &none);
    const char *told = take_notes(&arena);
    CHECK(str_starts(told, "error Couldn't save schedule: "));
    CHECK(strstr(told, "; schedule Night (22:00); ") && pilot.schedule.rules.count == 1);
    remove_folder(&arena, file);

    file = block_file("appsync.json");
    autopilot_set_program_rules(&pilot, &none);
    told = take_notes(&arena);
    CHECK(str_starts(told, "error Couldn't save app rules: ") && strstr(told, "; rule Game; "));
    remove_folder(&arena, file);

    file = block_file("zenscreen.json");
    autopilot_set_battery_options(&pilot, &none);
    told = take_notes(&arena);
    CHECK(str_starts(told, "error Couldn't save ZenScreen settings: "));
    CHECK(strstr(told, "; battery options; "));
    remove_folder(&arena, file);
    autopilot_set_schedule(&pilot, &none);
    autopilot_set_program_rules(&pilot, &none);
    end();
}

// ---- rotation

static void test_rotation(void) {
    begin();
    CHECK(!autopilot_needs_rotation(&pilot));
    autopilot_follow_rotation(&pilot);
    EXPECT("");
    preferences.auto_rotate = true;
    CHECK(autopilot_needs_rotation(&pilot));
    autopilot_follow_rotation(&pilot); // gaming monitors stay as they are
    EXPECT("rotate b 0; message Auto-rotated display to 0°; ");
    autopilot_follow_rotation(&pilot);
    EXPECT("");
    wires[1].values[VCP_ORIENTATION].current = 2;
    can_rotate = false;
    autopilot_follow_rotation(&pilot);
    autopilot_follow_rotation(&pilot);
    EXPECT("rotate b 90; "); // tried once
    can_rotate = true;
    Preferences before = preferences;
    before.auto_rotate = false;
    autopilot_preferences_changed(&pilot, &before);
    autopilot_follow_rotation(&pilot);
    EXPECT("rotate b 90; message Auto-rotated display to 90°; ");
    wires[1].values[VCP_ORIENTATION].current = 0xFF;
    autopilot_follow_rotation(&pilot);
    EXPECT("");
    end();
}

// ---- batteries

static void test_batteries(void) {
    begin();
    CHECK(!autopilot_needs_battery(&pilot));
    Request r = {.battery_options = {.pause_when_full = true, .dim_threshold = 20}};
    autopilot_set_battery_options(&pilot, &r);
    EXPECT("battery options; ");
    CHECK(autopilot_needs_battery(&pilot));
    CHECK(value_of(1, VCP_PD_IN) == 0); // 90 percent is full enough
    wires[1].values[VCP_BATTERY].current = 60;
    autopilot_care_for_batteries(&pilot);
    CHECK(value_of(1, VCP_PD_IN) == 0x0F00);

    // Switched off while it is paused: that has to be put back once more.
    wires[1].values[VCP_BATTERY].current = 90;
    autopilot_care_for_batteries(&pilot);
    CHECK(value_of(1, VCP_PD_IN) == 0);
    r = (Request){0};
    autopilot_set_battery_options(&pilot, &r);
    CHECK(value_of(1, VCP_PD_IN) == 0x0F00 && !autopilot_needs_battery(&pilot));
    size_t reads = wires[0].reads + wires[1].reads;
    autopilot_care_for_batteries(&pilot);
    CHECK(wires[0].reads + wires[1].reads == reads);
    end();
}

int main(void) {
    const char *home = use_private_home(&arena);
    test_schedule();
    test_programs();
    test_rules_after_a_failure();
    test_idle();
    test_undimming_after_a_failure();
    test_rules_while_dimmed();
    test_low_battery_while_dimmed();
    test_rules_that_are_not_saved();
    test_rotation();
    test_batteries();
    remove_folder(&arena, home);
    arena_release(&arena);
    return failures != 0;
}
