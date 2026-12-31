// What a person does in the app besides changing a monitor: profiles, the schedule, the rules for
// programs, shortcuts, the light bar and the dial, the computer's settings and updates. As in
// app.c, the service exists only as a list of requests.
#include "app_alone.h"

static App app;
static Arena arena;

static const char *said(void) {
    return app.toast.notice.kind ? app.toast.notice.text : "";
}
static bool can_undo(void) {
    return app.toast.notice.undo;
}
// What the pages do with the answer of an action. True when there was nothing wrong.
static bool goes_well(Notice notice) {
    app_say(&app, notice);
    return notice.kind != NOTICE_ERROR;
}

// ---- profiles

static void tell_profile(const char *name) {
    Event e = {.kind = EVENT_PROFILES};
    e.profiles.at = NEW(&e.arena, Profile);
    e.profiles.at[0] = (Profile){.name = str_dup(&e.arena, name), .model = "XG27ACDMS"};
    e.profiles.count = 1;
    tell(&app, e);
}

static void test_profiles(void) {
    start_with_monitors(&app, 1);
    CHECK(!goes_well(profiles_save_as(app.monitors.active, " \t ")) && service.count == 0);
    CHECK_TEXT(said(), "Type a name for the profile first");
    CHECK(goes_well(profiles_save_as(app.monitors.active, " Night ")));
    CHECK_TEXT(latest(REQUEST_SAVE_PROFILE)->profile.name, "Night");
    tell_profile("Night");
    CHECK(app.profiles.list.count == 1);

    profiles_apply(app.monitors.active, "Night", true);
    CHECK_TEXT(latest(REQUEST_APPLY_PROFILE)->profile.name, "Night");
    CHECK(latest(REQUEST_APPLY_PROFILE)->profile.keep
          && latest(REQUEST_APPLY_PROFILE)->monitor == 0);
    profiles_export("Night", "/tmp/night.json", true);
    CHECK_TEXT(latest(REQUEST_EXPORT_PROFILE)->export_profile.path, "/tmp/night.json");
    CHECK(latest(REQUEST_EXPORT_PROFILE)->export_profile.for_displaywidget);
    profiles_import("/tmp/day.json");
    CHECK_TEXT(latest(REQUEST_IMPORT_PROFILE)->import_profile.path, "/tmp/day.json");
    app_stop(&app);
}

static void test_deleting_a_profile(void) {
    start_with_monitors(&app, 1);
    goes_well(profiles_delete(&app.profiles, "Unheard"));
    CHECK_TEXT(said(), "Deleted profile \"Unheard\"");
    CHECK(!can_undo());
    tell_profile("Night");
    goes_well(profiles_delete(&app.profiles, "Night"));
    CHECK_TEXT(latest(REQUEST_DELETE_PROFILE)->profile.name, "Night");
    CHECK(can_undo());
    tell(&app, (Event){.kind = EVENT_PROFILES}); // the list is empty when undo is pressed
    app_undo(&app);
    CHECK_TEXT(latest(REQUEST_RESTORE_PROFILE)->restore_profile->name, "Night");
    CHECK_TEXT(said(), "Restored profile \"Night\"");
    app_undo(&app);
    CHECK(requests_of(REQUEST_RESTORE_PROFILE) == 1);
    app_stop(&app);
}

// ---- the schedule

static const Target DIM = {.kind = TARGET_BRIGHTNESS, .value = 20};
static const Target NIGHT = {.kind = TARGET_PROFILE, .profile = "Night"};
static const Target CINEMA = {.kind = TARGET_MODE, .value = 3};

static void test_schedule(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    const Schedule *s = &app.schedule.plan;
    CHECK(!goes_well(schedule_add(&app.schedule, 8, 0, NULL))
          && !goes_well(schedule_add(&app.schedule, 8, 0, &CINEMA)));
    CHECK(!goes_well(
        schedule_add(&app.schedule, 8, 0, &(Target){.kind = TARGET_PROFILE, .profile = ""})));
    CHECK_TEXT(said(), "Pick a brightness level or saved profile");
    CHECK(service.count == 0);
    CHECK(goes_well(schedule_add(&app.schedule, 22, 30, &NIGHT))
          && goes_well(schedule_add(&app.schedule, 8, 5, &DIM))
          && goes_well(schedule_add(&app.schedule, 99, 99, &DIM)));
    CHECK(s->count == 3 && s->at[0].hour == 8 && s->at[1].hour == 22 && s->at[2].hour == 23
          && s->at[2].minute == 59);
    CHECK_TEXT(s->at[0].name, "Brightness 20%");
    CHECK_TEXT(s->at[1].name, "Profile Night");
    CHECK(str_starts(s->at[0].id, "sched-0805-") && !str_eq(s->at[0].id, s->at[1].id));
    CHECK(s->at[0].brightness == 20 && !s->at[0].profile && s->at[1].brightness == KEEP_BRIGHTNESS);
    CHECK(latest(REQUEST_SCHEDULE)->schedule.count == 3);

    const char *id = str_dup(&arena, s->at[1].id);
    CHECK(goes_well(
        schedule_add(&app.schedule, 22, 30, &DIM))); // the time is taken: it gets the new target
    CHECK_TEXT(said(), "Updated 22:30 schedule");
    CHECK_TEXT(s->at[1].id, id);
    CHECK(s->count == 3 && !s->at[1].profile && s->at[1].brightness == 20);
    schedule_enable_entry(&app.schedule, 1, false);
    schedule_enable(&app.schedule, true);
    schedule_set_monitor(&app.schedule, "PA32UCG");
    const Schedule *sent = &latest(REQUEST_SCHEDULE)->schedule;
    CHECK(sent->enabled && !sent->at[1].enabled && str_eq(sent->monitor, "PA32UCG"));
    schedule_set_monitor(&app.schedule, NULL);
    CHECK(!s->monitor);

    forget_requests();
    schedule_enable_entry(&app.schedule, 3, false);
    goes_well(schedule_remove(&app.schedule, 3));
    CHECK(service.count == 0);
    goes_well(schedule_remove(&app.schedule, 1));
    CHECK_TEXT(said(), "Removed schedule entry 22:30");
    CHECK(s->count == 2 && s->at[1].hour == 23);
    app_undo(&app);
    CHECK(s->count == 3 && s->at[1].hour == 22 && !s->at[1].enabled);
    CHECK(latest(REQUEST_SCHEDULE)->schedule.count == 3 && !can_undo());
    app_stop(&app);
}

// A service that still answers the version before must not bring a removed entry back.
static void test_old_lists(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    goes_well(schedule_add(&app.schedule, 8, 0, &DIM));
    goes_well(program_rules_add(&app.program_rules, "game", &CINEMA));
    const BatteryOptions *battery = &app.battery.options;
    battery_set(&app.battery, &(BatteryOptions){.dim_when_low = true});
    CHECK(latest(REQUEST_BATTERY_OPTIONS)->battery_options.dim_when_low);
    tell_late(&app, (Event){.kind = EVENT_SCHEDULE}, 0);
    tell_late(&app, (Event){.kind = EVENT_PROGRAM_RULES}, 0);
    tell_late(&app, (Event){.kind = EVENT_BATTERY_OPTIONS}, 0);
    CHECK(app.schedule.plan.count == 1 && app.program_rules.rules.count == 1
          && battery->dim_when_low);
    tell(&app, (Event){.kind = EVENT_SCHEDULE, .schedule = {.active = "Night (22:00)"}});
    tell(&app, (Event){.kind = EVENT_PROGRAM_RULES, .program_rules = {.active = "game"}});
    tell(&app, (Event){.kind = EVENT_BATTERY_OPTIONS});
    CHECK(!app.schedule.plan.count && !app.program_rules.rules.count && !battery->dim_when_low);
    CHECK_TEXT(app.schedule.active, "Night (22:00)");
    CHECK_TEXT(app.program_rules.active, "game");
    app_stop(&app);
}

// ---- rules for programs

static void test_program_rules(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    const ProgramRules *rules = &app.program_rules.rules;
    CHECK(rules->default_mode == KEEP_MODE);
    CHECK(!goes_well(program_rules_add(&app.program_rules, "", &CINEMA))
          && !goes_well(program_rules_add(&app.program_rules, "game", NULL))
          && !goes_well(program_rules_add(&app.program_rules, "game", &DIM)));
    CHECK_TEXT(said(), "Type an app name and pick a picture mode or profile");
    CHECK(service.count == 0);
    CHECK(goes_well(program_rules_add(&app.program_rules, " game.exe ", &CINEMA))
          && goes_well(program_rules_add(&app.program_rules, "vlc", &NIGHT))
          && goes_well(program_rules_add(&app.program_rules, "mpv", &NIGHT)));
    CHECK_TEXT(rules->at[0].process, "game.exe");
    CHECK_TEXT(rules->at[0].name, "game");
    CHECK(rules->at[0].mode == 3 && !rules->at[0].profile);
    CHECK(rules->at[1].mode == KEEP_MODE && str_eq(rules->at[1].profile, "Night"));
    CHECK(!str_eq(rules->at[0].id, rules->at[1].id) && !str_eq(rules->at[1].id, rules->at[2].id));

    program_rules_enable(&app.program_rules, true);
    program_rules_set_monitor(&app.program_rules, "all");
    program_rules_set_default_mode(&app.program_rules, 2);
    program_rules_set_only_on_monitor(&app.program_rules, true);
    program_rules_enable_rule(&app.program_rules, 2, false);
    const ProgramRules *sent = &latest(REQUEST_PROGRAM_RULES)->program_rules;
    CHECK(sent->enabled && sent->default_mode == 2 && sent->only_when_on_monitor && sent->count == 3
          && !sent->at[2].enabled && str_eq(sent->monitor, "all"));

    forget_requests();
    goes_well(program_rules_remove(&app.program_rules, 3));
    program_rules_enable_rule(&app.program_rules, 3, true);
    CHECK(service.count == 0);
    goes_well(program_rules_remove(&app.program_rules, 0));
    CHECK_TEXT(said(), "Removed rule \"game\"");
    CHECK(rules->count == 2 && str_eq(rules->at[0].name, "vlc"));
    app_undo(&app);
    CHECK(rules->count == 3 && str_eq(rules->at[0].name, "game"));
    CHECK(latest(REQUEST_PROGRAM_RULES)->program_rules.count == 3);

    goes_well(program_rules_remove(&app.program_rules, 0)); // too late to undo
    pass(&app, 60000);
    app_undo(&app);
    CHECK(rules->count == 2);
    app_stop(&app);
}

// Rules and entries from the files have ids already.
static void test_new_ids(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    Event e = {.kind = EVENT_PROGRAM_RULES};
    e.program_rules.rules.at = NEW_ARRAY(&e.arena, ProgramRule, 3);
    e.program_rules.rules.count = 3;
    e.program_rules.rules.at[0].id = "rule-42";
    e.program_rules.rules.at[1].id = "by hand";
    tell(&app, e);
    goes_well(program_rules_add(&app.program_rules, "game", &CINEMA));
    CHECK_TEXT(app.program_rules.rules.at[3].id, "rule-43");
    e = (Event){.kind = EVENT_SCHEDULE};
    e.schedule.schedule.at = NEW(&e.arena, ScheduleEntry);
    e.schedule.schedule.count = 1;
    e.schedule.schedule.at[0] = (ScheduleEntry){.id = "sched-2100-50", .hour = 21};
    tell(&app, e);
    goes_well(schedule_add(&app.schedule, 22, 0, &DIM));
    CHECK_TEXT(app.schedule.plan.at[1].id, "sched-2200-51");
    app_stop(&app);
}

// ---- shortcuts

enum { CTRL_ALT = MOD_CTRL | MOD_ALT };
// Those that switch something would switch it back and forth while they are held.
enum { CTRL_ALT_ONCE = CTRL_ALT | SHORTCUT_ONCE };

// They are off until the person wants them.
static Shortcuts start_with_shortcuts(void) {
    start_with_monitors(&app, 1);
    CHECK(desktop_seen.key_count == 0);
    Shortcuts s = app.shortcuts.wanted;
    s.enabled = true;
    app_set_shortcuts(&app, &s);
    CHECK(preferences_load().shortcuts_enabled);
    forget_requests();
    return s;
}

// The key the app takes when the file says `name`, KEY_NONE when it takes none.
static int key_taken_for(const char *name) {
    ShortcutKeys keys = {0};
    Shortcuts one = {.enabled = true};
    one.at[0] = (Shortcut){.enabled = true, .keys = {.ctrl = true}};
    copy_text(one.at[0].keys.key, sizeof one.at[0].keys.key, name);
    desktop_seen.key_count = 0;
    shortcut_keys_take(&keys, &one);
    int key = desktop_seen.key_count ? desktop_seen.keys[0].key : KEY_NONE;
    shortcut_keys_release(&keys);
    CHECK(desktop_seen.key_count == 0);
    return key;
}

static void test_names_of_keys(void) {
    static const struct {
        const char *name;
        int key;
    } EXPECTED[] = {
        {"Up", KEY_UP},       {"PageUp", KEY_PAGE_UP}, {"pagedown", KEY_PAGE_DOWN},
        {"F1", KEY_F1},       {"F12", KEY_F12},        {"a", 'A'},
        {"7", '7'},           {"Return", KEY_ENTER},   {"Backspace", KEY_BACKSPACE},
        {"Space", KEY_SPACE}, {"F13", KEY_NONE},       {";", KEY_NONE},
        {"", KEY_NONE},       {"Unheard", KEY_NONE},
    };
    for (size_t i = 0; i < COUNT(EXPECTED); i++)
        CHECK(key_taken_for(EXPECTED[i].name) == EXPECTED[i].key);
}

static void test_shortcuts(void) {
    desktop_seen.taken_key = 'F';
    Shortcuts s = start_with_shortcuts();
    const Shortcuts *now = &app.shortcuts.wanted;
    int up = id_of_key(CTRL_ALT, KEY_UP), crosshair = id_of_key(CTRL_ALT_ONCE, 'C');
    CHECK(up >= 0 && crosshair >= 0 && id_of_key(CTRL_ALT_ONCE, 'F') < 0);
    shortcut_keys_pressed(&app.shortcuts, up, app.monitors.active);
    CHECK(latest(REQUEST_SHORTCUT)->shortcut.id == SHORTCUT_BRIGHTNESS_UP
          && latest(REQUEST_SHORTCUT)->shortcut.under_mouse);
    s.under_mouse = false;
    app_set_shortcuts(&app, &s);
    crosshair = id_of_key(CTRL_ALT_ONCE, 'C');
    shortcut_keys_pressed(&app.shortcuts, crosshair, app.monitors.active);
    CHECK(latest(REQUEST_SHORTCUT)->shortcut.id == SHORTCUT_CROSSHAIR
          && !latest(REQUEST_SHORTCUT)->shortcut.under_mouse);
    forget_requests();
    shortcut_keys_pressed(&app.shortcuts, 0, app.monitors.active);
    shortcut_keys_pressed(&app.shortcuts, 99999, app.monitors.active);
    CHECK(service.count == 0);

    // Alone the key could not be typed any more, so it is not taken.
    Shortcut *brighter = &s.at[SHORTCUT_BRIGHTNESS_UP];
    CHECK(brighter->id == SHORTCUT_BRIGHTNESS_UP);
    brighter->keys.ctrl = brighter->keys.alt = false;
    app_set_shortcuts(&app, &s);
    CHECK(id_of_key(0, KEY_UP) < 0 && id_of_key(CTRL_ALT, KEY_UP) < 0);
    CHECK(!shortcuts_load(true).at[SHORTCUT_BRIGHTNESS_UP].keys.ctrl);

    s.enabled = false;
    s.menu_gamepad = true;
    app_set_shortcuts(&app, &s);
    CHECK(desktop_seen.key_count == 0 && desktop_seen.has_gamepad);
    CHECK(!preferences_load().shortcuts_enabled);
    app_reset_shortcuts(&app); // they stay off
    CHECK(!now->enabled && now->at[SHORTCUT_BRIGHTNESS_UP].keys.ctrl
          && desktop_seen.key_count == 0);
    CHECK(!desktop_seen.has_gamepad && can_undo());
    app_undo(&app);
    CHECK(!now->at[SHORTCUT_BRIGHTNESS_UP].keys.ctrl && desktop_seen.has_gamepad);
    CHECK_TEXT(said(), "Restored hotkey bindings");
    s.enabled = true;
    app_set_shortcuts(&app, &s);
    CHECK(desktop_seen.key_count > 0);
    app_stop(&app);
    CHECK(desktop_seen.key_count == 0 && !desktop_seen.has_gamepad);
}

// Ctrl with the arrows belongs to other programs except while the monitor's menu is open.
static void test_menu_keys(void) {
    static const u8 CTRL = MOD_CTRL | SHORTCUT_REPEATS;
    static const Event OPENED = {.kind = EVENT_MENU_KEYS, .menu_keys = {.on = true}};
    static const Event CLOSED = {.kind = EVENT_MENU_KEYS};
    Shortcuts s = start_with_shortcuts();
    shortcut_keys_pressed(&app.shortcuts, id_of_key(CTRL_ALT_ONCE, '0'), 0);
    CHECK(latest(REQUEST_SHORTCUT)->shortcut.id == SHORTCUT_MENU_REMOTE);
    CHECK(id_of_key(CTRL, KEY_LEFT) < 0); // it may not open: some monitors can't be asked to
    tell(&app, OPENED);
    shortcut_keys_pressed(&app.shortcuts, id_of_key(CTRL, KEY_LEFT), 0);
    CHECK(latest(REQUEST_MENU_KEY)->menu_key == MENU_LEFT);
    shortcut_keys_pressed(&app.shortcuts, id_of_key(CTRL, KEY_ENTER), 0);
    CHECK(latest(REQUEST_MENU_KEY)->menu_key == MENU_ENTER);
    size_t all = desktop_seen.key_count;
    tell(&app, CLOSED);
    CHECK(id_of_key(CTRL, KEY_LEFT) < 0 && desktop_seen.key_count == all - 6);

    tell(&app, OPENED);
    s.menu_keys = false;
    app_set_shortcuts(&app, &s);
    CHECK(id_of_key(CTRL, KEY_LEFT) < 0);
    s.menu_keys = true;
    app_set_shortcuts(&app, &s); // the menu is still open
    CHECK(id_of_key(CTRL, KEY_LEFT) >= 0);
    s.enabled = false;
    app_set_shortcuts(&app, &s);
    CHECK(desktop_seen.key_count == 0);
    app_stop(&app);
}

// ---- light bar and dial

static void tell_lightbar(u8 brightness, u32 answers) {
    Event e = {.kind = EVENT_LIGHTBAR};
    e.lightbar = NEW(&e.arena, LightbarInfo);
    e.lightbar->count = 1;
    e.lightbar->active_preset = "Focus";
    e.lightbar->state.zones = (LightbarZones){
        .front_on = true, .rgb_on = true, .brightness = brightness, .kelvin = 4000};
    tell_late(&app, e, answers);
}

static void test_lightbar(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    lightbar_set_power(&app.lightbar, true);
    lightbar_set_glow(&app.lightbar, true, GLOW_BREATH, 1, 2, 3);
    lightbar_apply_preset(&app.lightbar, "Focus");
    lightbar_set_trigger(&app.lightbar, BAR_BY_TIME);
    lightbar_add_night(&app.lightbar, "Focus");
    CHECK(!lightbar_add_program(&app.lightbar, "game", "Focus") && service.count == 0);

    tell_lightbar(60, 0);
    CHECK(app_has_page(&app, PAGE_LIGHTBAR));
    lightbar_set_brightness(&app.lightbar, 80);
    const LightbarZones *z = &app.lightbar.bar->state.zones;
    CHECK(z->brightness == 80
          && latest(REQUEST_LIGHTBAR_BRIGHTNESS)->lightbar_brightness.percent == 80);
    tell_lightbar(60, service.last_number - 1);
    z = &app.lightbar.bar->state.zones;
    CHECK(z->brightness == 80);
    tell_lightbar(79, service.last_number);
    z = &app.lightbar.bar->state.zones;
    CHECK(z->brightness == 79);
    lightbar_set_glow(&app.lightbar, true, GLOW_BREATH, 1, 2, 3);
    CHECK(z->glow == GLOW_BREATH && z->b == 3
          && latest(REQUEST_LIGHTBAR_GLOW)->lightbar_glow.g == 2);
    lightbar_set_front(&app.lightbar, true, 40, 5000);
    CHECK(z->kelvin == 5000 && latest(REQUEST_LIGHTBAR_FRONT)->lightbar_front.brightness == 40);
    lightbar_set_power(&app.lightbar, false);
    CHECK(!z->front_on && !z->rgb_on && !latest(REQUEST_LIGHTBAR_POWER)->lightbar_power.on);

    lightbar_apply_preset(&app.lightbar, "Focus");
    lightbar_save_preset(&app.lightbar, "Relax");
    lightbar_reset_preset(&app.lightbar, "Game");
    CHECK_TEXT(latest(REQUEST_APPLY_LIGHTBAR_PRESET)->lightbar_preset.name, "Focus");
    CHECK_TEXT(latest(REQUEST_SAVE_LIGHTBAR_PRESET)->lightbar_preset.name, "Relax");
    CHECK_TEXT(latest(REQUEST_RESET_LIGHTBAR_PRESET)->lightbar_preset.name, "Game");
    tell(&app, (Event){.kind = EVENT_LIGHTBAR});
    CHECK(!app.lightbar.bar && !app_has_page(&app, PAGE_LIGHTBAR));
    app_stop(&app);
}

static void test_lightbar_rules(void) {
    enum { MOST_SLOTS = 10 };
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    tell_lightbar(60, 0);
    const LightbarRules *rules = &app.lightbar.rules;
    lightbar_set_trigger(&app.lightbar, BAR_BY_PROGRAM);
    lightbar_set_off(&app.lightbar, BAR_OFF_WITH_SCREEN);
    CHECK(!lightbar_add_program(&app.lightbar, "  ", "Focus") && !rules->program_count);
    CHECK(lightbar_add_program(&app.lightbar, " game ", "Focus")
          && lightbar_add_program(&app.lightbar, "vlc", "Relax"));
    const LightbarRules *sent = &latest(REQUEST_LIGHTBAR_RULES)->lightbar_rules;
    CHECK(sent->trigger == BAR_BY_PROGRAM && sent->off == BAR_OFF_WITH_SCREEN
          && sent->program_count == 2 && str_eq(sent->programs[0].process, "game")
          && sent->programs[1].enabled && str_eq(sent->programs[1].preset, "Relax"));
    lightbar_remove_program(&app.lightbar, 0);
    lightbar_remove_program(&app.lightbar, 1); // there is only one left
    CHECK(rules->program_count == 1 && str_eq(rules->programs[0].process, "vlc"));
    tell_late(&app, (Event){.kind = EVENT_LIGHTBAR_RULES}, 0);
    CHECK(rules->program_count == 1);

    for (int i = 0; i < MOST_SLOTS + 2; i++)
        lightbar_add_night(&app.lightbar, i ? "Relax" : "Focus");
    CHECK(rules->slot_count == MOST_SLOTS && rules->slots[0].start_hour == 22
          && rules->slots[0].end_hour == 6);
    lightbar_remove_slot(&app.lightbar, 0);
    lightbar_remove_slot(&app.lightbar, MOST_SLOTS);
    CHECK(rules->slot_count == MOST_SLOTS - 1 && str_eq(rules->slots[0].preset, "Relax"));
    tell(&app, (Event){.kind = EVENT_LIGHTBAR_RULES});
    CHECK(!rules->program_count && !rules->slot_count);
    app_stop(&app);
}

static void test_dial(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    dial_find_again();
    dial_choose_mode(DIAL_OSD);
    dial_choose_vibration(true);
    CHECK(requests_of(REQUEST_FIND_DIAL) == 1 && latest(REQUEST_DIAL_MODE)->dial_mode == DIAL_OSD
          && latest(REQUEST_DIAL_VIBRATION)->dial_vibration.on);
    app_stop(&app);
}

// ---- the computer

static void test_computer(void) {
    start_with_monitors(&app, 1);
    CHECK(!computer_display(&app.computer, &monitors_active(&app.monitors)->info));
    computer_read_again();
    computer_set_hdr(app.monitors.active, true);
    computer_rotate(app.monitors.active, 90);
    computer_hide_taskbar(true);
    computer_set_theme((OsThemes){.app_light = true});
    computer_list_color_profiles();
    computer_install_color_profile("/tmp/a.icc");
    CHECK(requests_of(REQUEST_READ_COMPUTER) == 1 && latest(REQUEST_HDR)->hdr.on
          && latest(REQUEST_ROTATE)->rotate.degrees == 90 && latest(REQUEST_TASKBAR)->taskbar.on
          && latest(REQUEST_THEME)->theme.app_light && !latest(REQUEST_THEME)->theme.system_light
          && requests_of(REQUEST_LIST_COLOR_PROFILES) == 1);
    CHECK(latest(REQUEST_HDR)->monitor == 0 && latest(REQUEST_ROTATE)->monitor == 0);
    CHECK_TEXT(latest(REQUEST_INSTALL_COLOR_PROFILE)->install_color_profile.path, "/tmp/a.icc");

    Event e = {.kind = EVENT_COMPUTER, .computer = {.has_taskbar = true, .display_count = 2}};
    e.computer.displays = NEW_ARRAY(&e.arena, OsDisplay, 2);
    e.computer.displays[0] = (OsDisplay){.id = "\\\\.\\DISPLAY2"};
    e.computer.displays[1] = (OsDisplay){.id = "\\\\.\\DISPLAY1", .orientation = 180};
    tell(&app, e);
    CHECK(app.computer.info.has_taskbar
          && computer_display(&app.computer, &monitors_active(&app.monitors)->info)->orientation
                 == 180);
    static const char *const FILES[] = {"/a.icc", "/b.icc"};
    tell(&app, (Event){.kind = EVENT_COLOR_PROFILES, .color_profiles = {FILES, 2}});
    CHECK(app.computer.color_profile_count == 2);

    app_say(&app, computer_start_at_sign_in(&app.computer, true));
    CHECK(desktop_seen.starts_at_sign_in && app.computer.starts_at_sign_in);
    desktop_seen.refuses_autostart = true;
    app_say(&app, computer_start_at_sign_in(&app.computer, false));
    CHECK(app.computer.starts_at_sign_in);
    CHECK_TEXT(said(), "Couldn't change launch at login: read-only");
    app_stop(&app);
}

static void test_same_display(void) {
    CHECK(same_display("\\\\.\\DISPLAY1#1", "\\\\.\\display1") && same_display("DP-1", "DP-1#0"));
    CHECK(!same_display("DP-1", "DP-10") && !same_display("DP-10", "DP-1")
          && !same_display("DP-1", "DP-2"));
}

// ---- updates

static void tell_release(bool available, bool by_hand) {
    static const UpdateInfo RELEASE = {.current = "2.0.0",
                                       .latest = "2.1.0",
                                       .tag = "v2.1.0",
                                       .asset_url = "https://example.com/a"};
    Event e = {.kind = EVENT_UPDATE, .update = {.info = RELEASE, .by_hand = by_hand}};
    e.update.info.available = available;
    tell(&app, e);
}

static void test_looking_for_updates(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    const UpdateView *v = &app.update;
    update_install(&app.update);
    CHECK(service.count == 0 && !update_has_banner(v));
    update_ask(&app.update);
    update_ask(&app.update);
    CHECK(v->is_checking && requests_of(REQUEST_CHECK_UPDATE) == 1
          && latest(REQUEST_CHECK_UPDATE)->check_update.by_hand);
    tell(&app, (Event){.kind = EVENT_UPDATE_CHECK_FAILED, .text = "no network"});
    CHECK_TEXT(said(), "Update check failed: no network");
    CHECK(!v->is_checking);
    tell_release(false, false);
    CHECK(!update_has_banner(v) && !str_eq(said(), "AsusDisplay 2.0.0 is up to date"));
    tell_release(false, true);
    CHECK_TEXT(said(), "AsusDisplay 2.0.0 is up to date");
    tell_release(true, false);
    CHECK(update_has_banner(v));
    update_dismiss(&app.update);
    tell_release(true, false);
    CHECK(!update_has_banner(v));
    tell_release(true, true); // who asks wants to hear about it after all
    CHECK(update_has_banner(v));
    app_stop(&app);
}

static void test_installing_an_update(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    const UpdateView *v = &app.update;
    tell_release(true, false);
    CHECK(update_installs_itself(&v->info));
    UpdateInfo other = v->info;
    other.kind = INSTALL_PACKAGE_MANAGER;
    CHECK(!update_installs_itself(&other));
    other = v->info;
    other.asset_url = NULL;
    CHECK(!update_installs_itself(&other));

    update_install(&app.update);
    update_install(&app.update);
    CHECK(requests_of(REQUEST_INSTALL_UPDATE) == 1);
    CHECK_TEXT(latest(REQUEST_INSTALL_UPDATE)->install_update.asset_url, "https://example.com/a");
    CHECK_TEXT(v->progress, "Downloading v2.1.0…");
    tell(&app, (Event){.kind = EVENT_UPDATE_PROGRESS, .text = "Checking the file"});
    CHECK_TEXT(v->progress, "Checking the file");
    tell(&app, (Event){.kind = EVENT_UPDATE_FAILED, .text = "disk full"});
    CHECK_TEXT(said(), "Update failed: disk full");
    CHECK(!v->progress[0]);

    UpdateOutcome by_person = {.message = "Install it yourself", .url = "https://example.com/r"};
    tell(&app, (Event){.kind = EVENT_UPDATE_DONE, .update_done = by_person});
    CHECK_TEXT(said(), "Install it yourself");
    CHECK_TEXT(desktop_seen.url, "https://example.com/r");
    CHECK(!app.quit);
    UpdateOutcome by_itself = {.message = "Restarting", .restarting = true};
    tell(&app, (Event){.kind = EVENT_UPDATE_DONE, .update_done = by_itself});
    CHECK(app.quit && str_eq(v->progress, "Restarting"));
    app_stop(&app);
}

int main(void) {
    static void (*const TESTS[])(void) = {
        test_profiles,
        test_deleting_a_profile,
        test_schedule,
        test_old_lists,
        test_program_rules,
        test_new_ids,
        test_names_of_keys,
        test_shortcuts,
        test_menu_keys,
        test_lightbar,
        test_lightbar_rules,
        test_dial,
        test_computer,
        test_same_display,
        test_looking_for_updates,
        test_installing_an_update,
    };
    const char *home = use_private_home(&arena);
    for (size_t i = 0; i < COUNT(TESTS); i++) {
        begin_anew(&arena, home);
        TESTS[i]();
    }
    forget_requests();
    remove_folder(&arena, home);
    arena_release(&arena);
    return failures != 0;
}
