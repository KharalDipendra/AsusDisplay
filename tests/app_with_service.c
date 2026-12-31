// The whole app but its window, with the service's thread and the local server, on a computer that
// exists only here. What the app and the service do by themselves is in app.c, app_automation.c
// and service.c; this is about what shows only when they work together.
#include "simulated_computer.h"
#include "app/app.h"
#include "app/monitor_rows.h"
#include "app/monitors_edit.h"
#include "base/config.h"
#include "remote/connection.h"
#include "saved/lightbar_rules.h"
#include "service/server.h"

static App app;
static Arena arena;

// ---- running the app

static void pump(void) {
    enum { LONGEST_MS = 20 };
    int timeout = app_next_timeout(&app);
    wait_to_be_woken(timeout < 0 ? LONGEST_MS : CLAMP((u32)timeout, 1, LONGEST_MS));
    app_update(&app);
}

// Runs the app until something is so.
#define WAIT(condition)                                                 \
    do {                                                                \
        enum { PATIENCE_MS = 10000 };                                   \
        u64 end = now_ms() + PATIENCE_MS;                               \
        while (!(condition) && now_ms() < end)                          \
            pump();                                                     \
        check(__FILE__, __LINE__, (condition), "in time: " #condition); \
    } while (0)

static bool are_read(size_t count) {
    const MonitorsView *v = &app.monitors;
    if (v->is_searching || v->count != count) return false;
    for (size_t i = 0; i < count; i++)
        if (!v->at[v->present[i]]->is_read) return false;
    return true;
}
// Everything that was changed has an answer.
static bool is_quiet(void) {
    const MonitorsView *v = &app.monitors;
    for (size_t i = 0; i < v->count; i++) {
        for (SettingId id = 0; id < SETTING_COUNT; id++)
            if (v->at[v->present[i]]->rows[id].request) return false;
    }
    return true;
}
static void start_app(size_t monitors) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    WAIT(are_read(monitors) && app.lightbar.is_known && app.dial.is_known);
}

static u16 shown_on(MonitorHandle monitor, SettingId id) {
    const MonitorView *m = monitors_get(&app.monitors, monitor);
    const Row *r = m ? monitor_row(m, id) : NULL;
    return r ? r->state.now.value : 0xDEAD;
}
static u16 shown(SettingId id) {
    return shown_on(app.monitors.active, id);
}
static MonitorHandle handle_of(const char *id) {
    const MonitorsView *v = &app.monitors;
    for (size_t i = 0; i < v->count; i++)
        if (str_eq(v->at[v->present[i]]->info.id, id)) return v->present[i];
    return NO_MONITOR;
}
static size_t changes(void) {
    const MonitorsView *v = &app.monitors;
    size_t count = 0;
    for (size_t i = 0; i < v->count; i++)
        count += monitor_changes(v, v->at[v->present[i]]);
    return count;
}
static const char *said(void) {
    return app.toast.notice.kind ? app.toast.notice.text : "";
}

// ---- changing settings

static void test_edit(void) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    CHECK_TEXT(said(), "");
    app_edit(&app, SETTING_BRIGHTNESS, 80);
    CHECK(shown(SETTING_BRIGHTNESS) == 80 && !is_quiet());
    WAIT(is_quiet());
    CHECK(value_of(d, VCP_BRIGHTNESS) == 80 && shown(SETTING_BRIGHTNESS) == 80 && changes() == 1);

    set_wire(&d->refuses, true); // the next one fails: back to what the monitor has
    app_edit(&app, SETTING_BRIGHTNESS, 20);
    CHECK(shown(SETTING_BRIGHTNESS) == 20);
    WAIT(is_quiet());
    CHECK(shown(SETTING_BRIGHTNESS) == 80);
    WAIT(app.toast.notice.kind == NOTICE_ERROR);
    CHECK_TEXT(said(), "Couldn't change Brightness: the monitor refused");
    set_wire(&d->refuses, false);
    app_revert(&app, SETTING_BRIGHTNESS);
    WAIT(is_quiet());
    CHECK(value_of(d, VCP_BRIGHTNESS) == 50 && changes() == 0);
    app_stop(&app);
}

static void test_dragging(void) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    set_wire(&wires.hold, true);
    app_edit(&app, SETTING_BRIGHTNESS, 1);
    WAIT(a_write_waits());
    for (u16 value = 2; value <= 40; value++) {
        app_edit(&app, SETTING_BRIGHTNESS, value);
        app_update(&app);
    }
    app_edit(&app, SETTING_CONTRAST, 7);
    WAIT(row_is_syncing(monitors_row(&app.monitors, SETTING_BRIGHTNESS)));
    set_wire(&wires.hold, false);
    bool jumped = false; // the answer to the first move must not pull the slider back
    for (u64 end = now_ms() + 5000; !is_quiet() && now_ms() < end; pump())
        jumped |= shown(SETTING_BRIGHTNESS) != 40;
    CHECK(!jumped && is_quiet());
    // The monitor sees the first and the last place only.
    CHECK(writes_to(d, VCP_BRIGHTNESS) == 2 && value_of(d, VCP_BRIGHTNESS) == 40);
    CHECK(value_of(d, VCP_CONTRAST) == 7);
    app_stop(&app);
}

static void test_linked_brightness(void) {
    struct Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    b->values[VCP_BRIGHTNESS].current = 30;
    start_app(2);
    Preferences p = app.preferences;
    p.sync_brightness = true;
    app_set_preferences(&app, &p);
    app_show_monitor(&app, handle_of("a"));
    app_edit(&app, SETTING_BRIGHTNESS, 70);
    WAIT(is_quiet());
    CHECK(value_of(a, VCP_BRIGHTNESS) == 70 && value_of(b, VCP_BRIGHTNESS) == 50);
    CHECK(changes() == 2);
    monitors_step_brightness(
        &app.monitors, -10,
        app.preferences.sync_brightness); // and is kept, so there is less to revert
    WAIT(shown_on(handle_of("a"), SETTING_BRIGHTNESS) == 60
         && shown_on(handle_of("b"), SETTING_BRIGHTNESS) == 40);
    WAIT(changes() == 0);
    app_stop(&app);
}

static void test_compare_and_leave(void) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    app_edit(&app, SETTING_BRIGHTNESS, 90);
    app_edit(&app, SETTING_VRR, 0);
    WAIT(is_quiet());
    monitors_compare(&app.monitors, true);
    WAIT(monitors_active(&app.monitors)->is_comparing && shown(SETTING_BRIGHTNESS) == 50);
    CHECK(value_of(d, VCP_BRIGHTNESS) == 50 && value_of(d, 0xFD) & 1);
    monitors_compare(&app.monitors, false);
    WAIT(!monitors_active(&app.monitors)->is_comparing && shown(SETTING_BRIGHTNESS) == 90);
    CHECK(value_of(d, VCP_BRIGHTNESS) == 90 && !(value_of(d, 0xFD) & 1));
    monitors_keep(&app.monitors);
    WAIT(changes() == 0);
    CHECK(!monitor_has_footer(&app.monitors, monitors_active(&app.monitors)));
    WAIT(str_eq(said(), "Kept current settings as baseline"));

    app_edit(&app, SETTING_BRIGHTNESS, 33);
    WAIT(is_quiet());
    app_leave(&app);
    CHECK(!app.quit);
    app_leave_and_revert(&app);
    WAIT(app.quit);
    CHECK(value_of(d, VCP_BRIGHTNESS) == 90);
    app_stop(&app);
}

static void test_leave_while_comparing(void) {
    struct Ddc *d = plug_gaming(0, "a");
    for (int keep = 0; keep < 2; keep++) {
        start_app(1);
        app_edit(&app, SETTING_BRIGHTNESS, 90);
        WAIT(is_quiet());
        monitors_compare(&app.monitors, true);
        WAIT(monitors_active(&app.monitors)->is_comparing);
        CHECK(value_of(d, VCP_BRIGHTNESS) == 50);
        app_leave(&app);
        CHECK(!app.quit && app.leaving == LEAVING_ASKED);
        if (keep)
            app_leave_and_keep(&app);
        else
            app_leave_and_revert(&app);
        WAIT(app.quit);
        app_stop(&app);
        CHECK(value_of(d, VCP_BRIGHTNESS) == (keep ? 90 : 50));
    }
}

static void test_question(void) {
    static const u8 VCP_POWER_MODE = 0xD6;
    struct Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    start_app(2);
    app_edit(&app, SETTING_POWER, 5);
    app_show_monitor(&app, 1 - app.monitors.active);
    app_go_ahead(&app); // the question was about the other monitor and went with it
    app_edit(&app, SETTING_POWER, 4);
    CHECK(app.question.is_shown);
    app_go_ahead(&app);
    WAIT(writes_to(a, VCP_POWER_MODE) + writes_to(b, VCP_POWER_MODE) == 1);
    app_stop(&app);
    CHECK(writes_to(a, VCP_POWER_MODE) + writes_to(b, VCP_POWER_MODE) == 1);
}

// ---- monitors that go and come back

static void test_unplugging(void) {
    struct Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    start_app(2);
    app_show_monitor(&app, handle_of("a"));
    set_wire(&wires.hold, true);
    app_edit(&app, SETTING_BRIGHTNESS, 10);
    WAIT(a_write_waits());
    set_wire(&a->is_plugged, false);
    set_wire(&wires.hold, false);
    WAIT(are_read(1));
    CHECK_TEXT(monitors_active(&app.monitors)->info.id, "b");
    CHECK(is_quiet());
    WAIT(str_starts(said(), "Lost connection to XG27ACDMS"));

    set_wire(&b->is_plugged, false);
    monitors_find_again(&app.monitors);
    WAIT(!app.monitors.is_searching && app.monitors.count == 0);
    CHECK_TEXT(app.monitors.hint, "Turn on DDC/CI in the monitor's menu");
    set_wire(&b->is_plugged, true);
    monitors_find_again(&app.monitors);
    WAIT(are_read(1));
    CHECK(!app.monitors.hint[0]);
    app_stop(&app);
}

// The driver was restarted or the monitor is off: it is still there, but says nothing for a while.
static void test_silent_monitor(void) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    set_wire(&d->is_silent, true);
    app_edit(&app, SETTING_BRIGHTNESS, 10);
    WAIT(app.monitors.count == 1 && monitors_active(&app.monitors)->is_lost);
    CHECK(app.monitors.hint[0] && is_quiet());
    request_send((Request){.kind = REQUEST_CHECK_DISPLAYS}); // still nothing: no endless search
    app_update(&app);
    set_wire(&d->is_silent, false);
    request_send((Request){.kind = REQUEST_CHECK_DISPLAYS});
    WAIT(are_read(1) && !monitors_active(&app.monitors)->is_lost);
    CHECK(shown(SETTING_BRIGHTNESS) == 50);
    app_edit(&app, SETTING_BRIGHTNESS, 20);
    WAIT(is_quiet());
    CHECK(value_of(d, VCP_BRIGHTNESS) == 20);
    app_stop(&app);
}

// ---- profiles and rules

static bool has_profile(const char *name) {
    const Profiles *profiles = &app.profiles.list;
    for (size_t i = 0; i < profiles->count; i++)
        if (str_eq(profiles->at[i].name, name)) return true;
    return false;
}

static void test_profiles(void) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    CHECK(profiles_save_as(app.monitors.active, "Night").kind != NOTICE_ERROR);
    WAIT(has_profile("Night") && str_eq(said(), "Saved profile \"Night\""));
    app_edit(&app, SETTING_BRIGHTNESS, 90);
    WAIT(is_quiet());
    profiles_apply(app.monitors.active, "Night", false);
    WAIT(shown(SETTING_BRIGHTNESS) == 50);
    CHECK(value_of(d, VCP_BRIGHTNESS) == 50);

    app_say(&app, profiles_delete(&app.profiles, "Night"));
    WAIT(!has_profile("Night"));
    app_undo(&app);
    WAIT(has_profile("Night"));
    CHECK(codes_have(&app.profiles.list.at[0].values.has, VCP_BRIGHTNESS));

    char *file = path_join(&arena, config_path(&arena, ""), "exported.json");
    profiles_export("Night", file, false);
    WAIT(path_exists(file) && str_starts(said(), "Exported"));
    profiles_import(path_join(&arena, config_path(&arena, ""), "missing.json"));
    WAIT(str_starts(said(), "Import failed: "));
    profiles_import(file);
    WAIT(str_starts(said(), "Imported profile \""));
    app_stop(&app);
}

// Rules are still there after a restart, and new ones get other ids.
static void test_restart(void) {
    static const Target CINEMA = {.kind = TARGET_MODE, .value = 2};
    static const Target DIM = {.kind = TARGET_BRIGHTNESS, .value = 20};
    const ProgramRules *rules = &app.program_rules.rules;
    plug_gaming(0, "a");
    start_app(1);
    CHECK(program_rules_add(&app.program_rules, "game.exe", &CINEMA).kind != NOTICE_ERROR
          && schedule_add(&app.schedule, 22, 30, &DIM).kind != NOTICE_ERROR);
    app_stop(&app);
    start_app(1);
    WAIT(rules->count == 1 && app.schedule.plan.count == 1);
    CHECK(str_starts(rules->at[0].process, "game") && app.schedule.plan.at[0].hour == 22);
    CHECK(program_rules_add(&app.program_rules, "film", &CINEMA).kind != NOTICE_ERROR);
    CHECK(!str_eq(rules->at[0].id, rules->at[1].id));
    app_stop(&app);
}

static void test_program_rules(void) {
    static const Target CINEMA = {.kind = TARGET_MODE, .value = 2};
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    program_rules_set_default_mode(&app.program_rules, 4);
    CHECK(program_rules_add(&app.program_rules, "game.exe", &CINEMA).kind != NOTICE_ERROR);
    program_rules_enable(&app.program_rules, true);
    set_foreground("game");
    WAIT(value_of(d, 0xDC) == 2 && app.program_rules.active);
    CHECK_TEXT(app.program_rules.active, "game");
    WAIT(shown(SETTING_MODE) == 2);
    set_foreground("editor");
    WAIT(value_of(d, 0xDC) == 4 && !app.program_rules.active);
    app_stop(&app);
}

static void test_schedule_and_idle(void) {
    static const Target DIM = {.kind = TARGET_BRIGHTNESS, .value = 15};
    const MonitorsView *v = &app.monitors;
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    CHECK(schedule_add(&app.schedule, 0, 0, &DIM).kind
          != NOTICE_ERROR); // the only entry, so it is in effect all day
    schedule_enable(&app.schedule, true);
    WAIT(app.schedule.active && shown(SETTING_BRIGHTNESS) == 15);
    CHECK_TEXT(app.schedule.active, "Brightness 15% (00:00)");
    WAIT(changes() == 0);
    schedule_enable(&app.schedule, false);

    Preferences p = app.preferences;
    p.idle_dim_minutes = 1;
    p.idle_dim_level = 3;
    app_set_preferences(&app, &p);
    set_idle(120000);
    WAIT(v->is_idle_dimmed && value_of(d, VCP_BRIGHTNESS) == 3);
    set_idle(0);
    WAIT(!v->is_idle_dimmed && value_of(d, VCP_BRIGHTNESS) == 15);
    set_idle(120000);
    WAIT(v->is_idle_dimmed && value_of(d, VCP_BRIGHTNESS) == 3);
    CHECK(changes() == 0);
    app_stop(&app); // put back on the way out
    CHECK(value_of(d, VCP_BRIGHTNESS) == 15);
}

// ---- the computer and the light bar

static void test_computer(void) {
    plug_gaming(0, "a");
    computer.has_screen = true;
    start_app(1);
    WAIT(computer_display(&app.computer, &monitors_active(&app.monitors)->info));
    computer_rotate(app.monitors.active, 90);
    WAIT(computer_display(&app.computer, &monitors_active(&app.monitors)->info)
         && computer_display(&app.computer, &monitors_active(&app.monitors)->info)->orientation
                == 90);
    computer_set_hdr(app.monitors.active, true);
    WAIT(app.toast.notice.kind == NOTICE_ERROR);
    CHECK_TEXT(said(), "no HDR on a");
    monitors_ask(&app.monitors, REQUEST_DEVICE_REPORT);
    WAIT(computer.clipboard[0]);
    app_stop(&app);
}

#ifndef _WIN32
// Inside an AppImage the variable says where the program is, so here the test says it.
static void check_entry(const char *program, const char *line) {
    set_variable("APPIMAGE", program);
    app_say(&app, computer_start_at_sign_in(&app.computer, true));
    CHECK(app.computer.starts_at_sign_in);
    const char *entry = read_text(&arena, config_path(&arena, "../autostart/asusdisplay.desktop"));
    CHECK(entry && str_starts(entry, "[Desktop Entry]\nType=Application\nName=AsusDisplay\n"));
    CHECK(entry && strstr(entry, line) && strstr(entry, "\nIcon=asusdisplay\n"));
}
// Only on Linux: on Windows it would be the real registry of whoever runs the tests.
static void test_start_at_sign_in(void) {
    plug_gaming(0, "a");
    start_app(1);
    CHECK(!app.computer.starts_at_sign_in);
    app_say(&app, computer_start_at_sign_in(&app.computer,
                                            false)); // removing what is not there is no error
    CHECK_TEXT(said(), "");
    check_entry("/usr/bin/asusdisplay-gui", "\nExec=/usr/bin/asusdisplay-gui --tray\n");
    check_entry("/opt/My Apps/asusdisplay", "\nExec=\"/opt/My Apps/asusdisplay\" --tray\n");
    check_entry("/tmp/100%$a\"b\\c", "\nExec=\"/tmp/100%%\\$a\\\"b\\\\\\\\c\" --tray\n");
    app_stop(&app);
    start_app(1);
    CHECK(app.computer.starts_at_sign_in);
    app_say(&app, computer_start_at_sign_in(&app.computer, false));
    CHECK(!app.computer.starts_at_sign_in);
    app_stop(&app);
}
#endif

static void test_lightbar(void) {
    const LightbarView *v = &app.lightbar;
    plug_gaming(0, "a");
    computer.has_lightbar = true;
    start_app(1);
    CHECK(v->bar && app_has_page(&app, PAGE_LIGHTBAR));
    if (v->bar) {
        CHECK(v->bar->count == 1 && v->bar->presets.count > 1);
        const char *preset = str_dup(&arena, v->bar->presets.at[0].name);
        size_t before = lightbar_writes();
        lightbar_set_front(&app.lightbar, true, 42, 5000);
        lightbar_set_glow(&app.lightbar, true, GLOW_STATIC, 1, 2, 3);
        WAIT(lightbar_writes() >= before + 2);
        CHECK(v->bar->state.zones.brightness == 42 && v->bar->state.zones.b == 3);
        lightbar_save_preset(&app.lightbar, preset);
        lightbar_set_trigger(&app.lightbar, BAR_BY_PROGRAM);
        CHECK(lightbar_add_program(&app.lightbar, "game", preset));
    }
    monitors_find_again(&app.monitors); // the answer has what was saved
    WAIT(are_read(1));
    app_stop(&app);
    LightbarRules saved = lightbar_rules_load(&arena);
    CHECK(saved.trigger == BAR_BY_PROGRAM && saved.program_count == 1);
}

// ---- keyboard and gamepad

static void test_shortcuts(void) {
    enum { CTRL_ALT = MOD_CTRL | MOD_ALT, CTRL = MOD_CTRL | SHORTCUT_REPEATS };
    static const u8 VCP_MENU = 0xEB;
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    Shortcuts s = app.shortcuts.wanted;
    s.enabled = true;
    app_set_shortcuts(&app, &s);
    shortcut_keys_pressed(&app.shortcuts, id_of_key(CTRL_ALT, KEY_UP), app.monitors.active);
    WAIT(value_of(d, VCP_BRIGHTNESS) > 50
         && shown(SETTING_BRIGHTNESS) == value_of(d, VCP_BRIGHTNESS));
    WAIT(changes() == 0);
    shortcut_keys_pressed(&app.shortcuts, id_of_key(CTRL_ALT | SHORTCUT_ONCE, '0'),
                          app.monitors.active);
    WAIT(value_of(d, VCP_MENU) == MENU_OPEN && id_of_key(CTRL, KEY_DOWN) >= 0);
    shortcut_keys_pressed(&app.shortcuts, id_of_key(CTRL, KEY_DOWN), app.monitors.active);
    WAIT(value_of(d, VCP_MENU) == MENU_DOWN);

    s.enabled = false;
    s.menu_gamepad = true;
    app_set_shortcuts(&app, &s);
    press((Pad){.toggle = true});
    press((Pad){.a = true});
    WAIT(value_of(d, VCP_MENU) == MENU_ENTER);
    press((Pad){.start = true}); // closes the menu that the keyboard opened
    WAIT(value_of(d, VCP_MENU) == MENU_CLOSE);
    app_stop(&app);
    CHECK(computer.key_count == 0);
}

// The keys go to the menu that is open, also when the app shows another monitor.
static void test_menu_on_another_tab(void) {
    enum { MENU = MOD_CTRL | MOD_ALT | SHORTCUT_ONCE, CTRL = MOD_CTRL | SHORTCUT_REPEATS };
    static const u8 VCP_MENU = 0xEB;
    struct Ddc *a = plug_gaming(0, "a"), *b = plug_gaming(1, "b");
    start_app(2);
    Shortcuts s = app.shortcuts.wanted;
    s.enabled = true;
    app_set_shortcuts(&app, &s);
    app_show_monitor(&app, handle_of("a"));
    shortcut_keys_pressed(&app.shortcuts, id_of_key(MENU, '0'), app.monitors.active);
    WAIT(value_of(a, VCP_MENU) == MENU_OPEN && id_of_key(CTRL, KEY_DOWN) >= 0);
    app_show_monitor(&app, handle_of("b"));
    shortcut_keys_pressed(&app.shortcuts, id_of_key(CTRL, KEY_DOWN), app.monitors.active);
    WAIT(value_of(a, VCP_MENU) == MENU_DOWN);
    CHECK(writes_to(b, VCP_MENU) == 0);
    shortcut_keys_pressed(&app.shortcuts, id_of_key(MENU, '0'), app.monitors.active);
    WAIT(value_of(b, VCP_MENU) == MENU_OPEN);
    CHECK(value_of(a, VCP_MENU) == MENU_CLOSE);
    shortcut_keys_pressed(&app.shortcuts, id_of_key(MENU, '0'), app.monitors.active);
    WAIT(value_of(b, VCP_MENU) == MENU_CLOSE && id_of_key(CTRL, KEY_DOWN) < 0);

    shortcut_keys_pressed(&app.shortcuts, id_of_key(MENU, '0'), app.monitors.active);
    WAIT(id_of_key(CTRL, KEY_DOWN) >= 0);
    set_wire(&b->is_plugged, false);
    monitors_find_again(&app.monitors);
    WAIT(app.monitors.count == 1 && id_of_key(CTRL, KEY_DOWN) < 0);
    app_stop(&app);
}

// ---- the command-line tool and a second start

static void test_server(void) {
    struct Ddc *d = plug_gaming(0, "a");
    CHECK(!server_show_running(NO_MONITOR, NULL, false));
    start_app(1);
    app.show_window = false;
    CHECK(server_show_running(0, "hotkeys", true));
    WAIT(app.show_window && app.page == PAGE_SHORTCUTS);
    const char *answer = ipc_send_line(
        &arena, "CLI {\"cmd\":\"set\",\"feature\":\"brightness\",\"value\":\"61\"}", 5000);
    CHECK(answer && str_starts(answer, "{\"ok\":true"));
    CHECK(value_of(d, VCP_BRIGHTNESS) == 61);
    WAIT(shown(SETTING_BRIGHTNESS) == 61);
    // What the tool sets is not a change to revert. The service tells the value first, and then
    // that it is kept.
    WAIT(changes() == 0);
    app_stop(&app);
    CHECK(!server_show_running(NO_MONITOR, NULL, false));
}

// ---- leaving

static void let_go_later(void *unused) {
    (void)unused;
    sleep_ms(100);
    set_wire(&wires.hold, false);
}
static void ask_while_leaving(void *unused) {
    (void)unused;
    Arena t = {0};
    ipc_send_line(&t, "CLI {\"cmd\":\"set\",\"feature\":\"brightness\",\"value\":\"77\"}", 5000);
    arena_release(&t);
}

// The app finishes what was asked for before it goes.
static void test_last_requests(void) {
    struct Ddc *d = plug_gaming(0, "a");
    start_app(1);
    set_wire(&wires.hold, true);
    app_edit(&app, SETTING_BRIGHTNESS, 11);
    WAIT(a_write_waits());
    app_edit(&app, SETTING_BRIGHTNESS, 12);
    app_edit(&app, SETTING_CONTRAST, 13);
    profiles_save_as(app.monitors.active, "Last");
    app_edit(&app, SETTING_VRR, 0);
    Thread helper;
    CHECK(thread_start(&helper, let_go_later, NULL));
    app_stop(&app);
    thread_join(helper);
    CHECK(value_of(d, VCP_BRIGHTNESS) == 12 && value_of(d, VCP_CONTRAST) == 13
          && !(value_of(d, 0xFD) & 1));
    Profile saved;
    CHECK(profile_load(&arena, "Last", &saved, NULL));
    CHECK(app.quit && !event_take(&(Event){0}));
}

// The tool waits for its answer while the app goes.
static void test_last_question(void) {
    struct Ddc *d = plug_gaming(0, "a");
    Thread helper, caller;
    start_app(1);
    set_wire(&wires.hold, true);
    CHECK(thread_start(&caller, ask_while_leaving, NULL));
    WAIT(a_write_waits());
    CHECK(thread_start(&helper, let_go_later, NULL));
    app_stop(&app);
    thread_join(helper);
    thread_join(caller);
    CHECK(value_of(d, VCP_BRIGHTNESS) == 77);
}

static void test_leaving_while_starting(void) {
    plug_gaming(0, "a");
    for (u32 i = 0; i < 5; i++) {
        app_start(&app, &(AppOptions){.monitor = NO_MONITOR, .hidden = true, .page = "settings"});
        CHECK(!app.show_window && app.page == PAGE_PREFERENCES);
        sleep_ms(i * 3);
        app_stop(&app);
    }
}

// Back to a computer where the app was never used. By itself it would ask for updates.
static void begin_anew(const char *home) {
    remove_folder(&arena, home);
    make_dirs(home, NULL);
    unplug_everything();
    write_text(config_path(&arena, "settings.json"),
               "{\"auto_check_updates\":false,\"appsync_poll_ms\":500}", NULL);
}

int main(void) {
    static void (*const TESTS[])(void) = {
        test_edit,
        test_dragging,
        test_linked_brightness,
        test_compare_and_leave,
        test_leave_while_comparing,
        test_question,
        test_unplugging,
        test_silent_monitor,
        test_profiles,
        test_restart,
        test_program_rules,
        test_schedule_and_idle,
        test_computer,
#ifndef _WIN32
        test_start_at_sign_in,
#endif
        test_lightbar,
        test_shortcuts,
        test_menu_on_another_tab,
        test_server,
        test_last_requests,
        test_last_question,
        test_leaving_while_starting,
    };
    const char *home = use_private_home(&arena);
    for (size_t i = 0; i < COUNT(TESTS); i++) {
        begin_anew(home);
        TESTS[i]();
    }
    remove_folder(&arena, home);
    arena_release(&arena);
    return failures != 0;
}
