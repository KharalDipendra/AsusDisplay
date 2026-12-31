// What the app knows about monitors, and what a person can do to them. As in app.c, the service
// exists only as a list of requests.
#include "app_alone.h"
#include "app/monitors_edit.h"

static App app;
static Arena arena;
// The folder the app takes for the home of the person.
static const char *home;

// ---- monitors come and go

static void test_first_monitors(void) {
    static const char *const MODELS[] = {GAMING_OLED, "PA32UCG", GAMING_OLED};
    app_start(&app, &(AppOptions){.monitor = 1, .list_missing = true});
    CHECK(service.runs && service.lists_missing && app.monitors.is_searching && app.show_window);
    CHECK(!monitors_active(&app.monitors) && !monitors_row(&app.monitors, SETTING_BRIGHTNESS));

    Event none = monitors_event(MODELS, 0);
    none.monitors.hint = str_dup(&none.arena, "Turn on DDC/CI in the monitor's menu");
    tell(&app, none);
    CHECK(!app.monitors.is_searching && service.count == 0);
    CHECK_TEXT(app.monitors.hint, "Turn on DDC/CI in the monitor's menu");
    app_edit(&app, SETTING_BRIGHTNESS, 5); // nothing to change, and nothing to crash
    monitors_revert_all(&app.monitors);
    monitors_step_brightness(&app.monitors, 5, app.preferences.sync_brightness);
    CHECK(service.count == 0);

    tell(&app, monitors_event(MODELS, 3));
    CHECK(app.monitors.active == 1 && app.monitors.count == 3 && !app.monitors.hint[0]);
    CHECK(latest(REQUEST_SHOWN)->monitor == 1 && latest(REQUEST_READ)->monitor == 1);

    const MonitorsView *v = &app.monitors;
    CHECK_TEXT(monitor_label(&arena, v, monitors_get(v, 0)), "XG27ACDMS (1)");
    CHECK_TEXT(monitor_label(&arena, v, monitors_get(v, 1)), "PA32UCG");
    CHECK_TEXT(monitor_label(&arena, v, monitors_get(v, 2)), "XG27ACDMS (3)");
    CHECK_TEXT(monitor_details(&arena, monitors_get(v, 0)), "OLED · DP-1");
    CHECK_TEXT(monitor_details(&arena, monitors_get(v, 1)), "ProArt · DP-2");
    app_stop(&app);
    CHECK(!service.runs && app.quit);
}

static ColorReport *report_for(Arena *a, const char *serial) {
    ColorReport *report = NEW(a, ColorReport);
    *report = (ColorReport){.model = "PA32UCG",
                            .serial = str_dup(a, serial),
                            .date = "2026-01-01",
                            .color_meter = "CA-410"};
    return report;
}

static void test_unplugging(void) {
    static const char *const BOTH[] = {GAMING_OLED, "PA32UCG"};
    static const char *const SECOND[] = {NULL, "PA32UCG"};
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    tell(&app, monitors_event(BOTH, 2));
    read_gaming(&app, 0);
    Event report = {.kind = EVENT_COLOR_REPORT, .monitor = 1};
    report.color_report = report_for(&report.arena, "SERIAL2");
    tell(&app, report);
    const MonitorView *second = monitors_get(&app.monitors, 1);
    app_edit(&app, SETTING_POWER, 5);
    CHECK(app.question.is_shown);

    tell(&app, monitors_event(SECOND, 2)); // the active one is gone, and the question with it
    CHECK(app.monitors.count == 1 && app.monitors.active == 1);
    CHECK(monitors_active(&app.monitors) == second && !monitors_get(&app.monitors, 0));
    CHECK(!app.question.is_shown);
    CHECK(second->report && str_eq(second->report->serial, "SERIAL2"));
    read_gaming(&app, 0); // too late, it is not there any more
    CHECK(!monitors_get(&app.monitors, 0));

    monitors_find_again(&app.monitors);
    CHECK(app.monitors.is_searching && requests_of(REQUEST_FIND_MONITORS) == 1
          && requests_of(REQUEST_FIND_LIGHTBAR) == 1);
    tell(&app, monitors_event(BOTH, 2)); // it comes back in its old place
    CHECK(app.monitors.count == 2 && app.monitors.active == 1);
    CHECK(monitors_get(&app.monitors, 0) && !monitors_get(&app.monitors, 0)->is_read);
    app_show_monitor(&app, 7);
    CHECK(app.monitors.active == 1);
    request_send((Request){.kind = REQUEST_CHECK_DISPLAYS});
    CHECK(requests_of(REQUEST_CHECK_DISPLAYS) == 1);
    app_stop(&app);
}

static void test_lost_monitor(void) {
    start_with_monitors(&app, 1);
    app_edit(&app, SETTING_MODE, 5);
    const MonitorView *m = monitors_active(&app.monitors);
    CHECK(m->is_changing_mode);
    Event lost = {.kind = EVENT_LOST, .monitor = 0};
    lost.lost.hint = str_dup(&lost.arena, "Is it switched on?");
    tell(&app, lost);
    CHECK(m->is_lost && !m->is_changing_mode && !row(&app, SETTING_MODE)->request);
    CHECK_TEXT(app.monitors.hint, "Is it switched on?");
    read_gaming(&app, 0);
    CHECK(!m->is_lost && !app.monitors.hint[0] && value_shown(&app, SETTING_MODE) == 4);
    app_stop(&app);
}

// ---- changing a setting

static void answer(SettingId id, u16 value, u16 max, u32 answers) {
    Told now = {id, value, max, LOCK_NONE};
    Event e = settings_event(0, GAMING_OLED, &now, 1, false);
    e.settings.at[0].base = 50;
    tell_late(&app, e, answers);
}

static void test_edit(void) {
    char text[READING_TEXT];
    start_with_monitors(&app, 1);
    app_edit(&app, SETTING_BRIGHTNESS, 80);
    const Request *r = latest(REQUEST_EDIT);
    CHECK(r->monitor == 0 && r->edit.edit.id == SETTING_BRIGHTNESS && r->edit.edit.amount == 80);
    CHECK(r->edit.edit.kind == EDIT_SET && !r->edit.edit.force && !r->edit.keep);
    const Row *brightness = monitors_row(&app.monitors, SETTING_BRIGHTNESS);
    CHECK(value_shown(&app, SETTING_BRIGHTNESS) == 80 && brightness->request == r->number);
    reading_text(brightness->state.setting, &brightness->state.now, text);
    CHECK_TEXT(text, "80 / 100");
    CHECK(!row_is_syncing(brightness));

    app_update(&app); // "Syncing…" when the answer takes long
    app.redraw = false;
    CHECK(app_next_timeout(&app) == 120);
    pass(&app, 119);
    CHECK(!app.redraw && !row_is_syncing(brightness));
    pass(&app, 1);
    CHECK(app.redraw && row_is_syncing(brightness) && app_next_timeout(&app) == -1);

    tell(&app, (Event){.kind = EVENT_EDIT_DONE, .monitor = 0, .edit_done = {SETTING_BRIGHTNESS}});
    CHECK(!brightness->request && !row_is_syncing(brightness));
    CHECK(monitor_changes(&app.monitors, monitors_active(&app.monitors)) == 1);
    CHECK_TEXT(monitors_changes_text(&arena, &app.monitors), "XG27ACDMS (1 change)");

    app_edit(&app, SETTING_BRIGHTNESS, 20); // it fails: back to what the monitor has
    answer(SETTING_BRIGHTNESS, 80, 100, service.last_number);
    CHECK(value_shown(&app, SETTING_BRIGHTNESS) == 80 && !brightness->request);

    app_revert(&app, SETTING_BRIGHTNESS);
    CHECK(latest(REQUEST_EDIT)->edit.edit.amount == 50 && !latest(REQUEST_EDIT)->edit.keep);
    CHECK(value_shown(&app, SETTING_BRIGHTNESS) == 50);
    CHECK(monitor_changes(&app.monitors, monitors_active(&app.monitors)) == 0);
    app_edit_and_keep(&app, SETTING_CONTRAST, 30);
    CHECK(latest(REQUEST_EDIT)->edit.keep && value_shown(&app, SETTING_CONTRAST) == 30);
    forget_requests();
    app_revert(&app, SETTING_VOLUME); // takes no part in undo
    CHECK(service.count == 0);
    app_stop(&app);
}

// The answers to the first moves must not pull the slider back.
static void test_dragging(void) {
    start_with_monitors(&app, 1);
    app_edit(&app, SETTING_BRIGHTNESS, 1);
    u32 first = service.last_number;
    for (u16 value = 2; value <= 40; value++)
        app_edit(&app, SETTING_BRIGHTNESS, value);
    u32 last = service.last_number;
    answer(SETTING_BRIGHTNESS, 1, 100, first);
    CHECK(value_shown(&app, SETTING_BRIGHTNESS) == 40);
    CHECK(row(&app, SETTING_BRIGHTNESS)->request == last);
    Event done = {.kind = EVENT_EDIT_DONE, .monitor = 0, .edit_done = {SETTING_BRIGHTNESS}};
    tell_late(&app, done, first);
    CHECK(row(&app, SETTING_BRIGHTNESS)->request == last);
    tell_late(&app, settings_event(0, GAMING_OLED, GAMING_ANSWERS, COUNT(GAMING_ANSWERS), true),
              first);
    CHECK(value_shown(&app, SETTING_BRIGHTNESS) == 40);
    tell_late(&app, done, last);
    CHECK(!row(&app, SETTING_BRIGHTNESS)->request && value_shown(&app, SETTING_BRIGHTNESS) == 40);
    app_stop(&app);
}

static void test_another_mode(void) {
    static const Told MODE[] = {{SETTING_MODE, 5, 10, LOCK_NONE},
                                {SETTING_BRIGHTNESS, 70, 100, LOCK_NONE}};
    start_with_monitors(&app, 1);
    const MonitorView *m = monitors_active(&app.monitors);
    app_edit(&app, SETTING_MODE, 5);
    CHECK(m->is_changing_mode);
    answer(SETTING_CONTRAST, 81, 100, service.last_number - 1);
    CHECK(m->is_changing_mode && value_shown(&app, SETTING_MODE) == 5);
    Event settled = settings_event(0, GAMING_OLED, MODE, COUNT(MODE), false);
    settled.settings.is_new_mode = true;
    tell(&app, settled);
    CHECK(!m->is_changing_mode && value_shown(&app, SETTING_BRIGHTNESS) == 70);

    app_edit(&app, SETTING_MODE, 4);
    u32 before = service.last_number;
    app_edit(&app, SETTING_MODE, 2); // and at once another one
    settled = settings_event(0, GAMING_OLED, MODE, COUNT(MODE), false);
    settled.settings.is_new_mode = true;
    tell_late(&app, settled, before);
    CHECK(m->is_changing_mode && value_shown(&app, SETTING_MODE) == 2);
    app_stop(&app);
}

// With the preference on, all monitors move by the same amount.
static void test_linked_brightness(void) {
    static const Told DARKER[] = {{SETTING_BRIGHTNESS, 10, 60, LOCK_NONE}};
    start_with_monitors(&app, 3);
    tell(&app, settings_event(1, GAMING_OLED, DARKER, 1, true));
    monitors_step_brightness(&app.monitors, -10, app.preferences.sync_brightness);
    CHECK(requests_of(REQUEST_EDIT) == 1);
    const Request *step = latest(REQUEST_EDIT);
    CHECK(step->edit.edit.kind == EDIT_STEP && step->edit.edit.amount == -10 && step->edit.keep);

    Preferences p = app.preferences;
    p.sync_brightness = true;
    app_set_preferences(&app, &p);
    CHECK(preferences_load().sync_brightness);
    forget_requests();
    app_edit(&app, SETTING_BRIGHTNESS, 70);
    CHECK(requests_of(REQUEST_EDIT) == 3);
    CHECK(service.at[0].edit.edit.amount == 70 && service.at[1].edit.edit.amount == 30
          && service.at[2].edit.edit.amount == 70);
    app_edit(&app, SETTING_BRIGHTNESS, 0);
    CHECK(monitor_row(monitors_get(&app.monitors, 1), SETTING_BRIGHTNESS)->state.now.value == 0);
    app_edit(&app, SETTING_BRIGHTNESS, 100);
    CHECK(monitor_row(monitors_get(&app.monitors, 1), SETTING_BRIGHTNESS)->state.now.value == 60);
    CHECK_TEXT(monitors_changes_text(&arena, &app.monitors),
               "XG27ACDMS (1 change), XG27ACDMS (1 change), XG27ACDMS (1 change)");
    forget_requests();
    monitors_step_brightness(&app.monitors, 5, app.preferences.sync_brightness);
    CHECK(requests_of(REQUEST_EDIT) == 3);
    app_stop(&app);
}

// ---- why a setting can't be changed

static const char *lock_text(SettingId id) {
    static char text[160];
    const MonitorView *m = monitors_active(&app.monitors);
    return row_lock_text(m, row(&app, id), computer_sends_hdr(&app.computer, &m->info), text);
}
static void lock_setting(SettingId id, Lock lock) {
    Told locked = {id, 0, 0, lock};
    tell(&app, settings_event(0, GAMING_OLED, &locked, 1, false));
}
static void test_locks(void) {
    start_with_monitors(&app, 1);
    CHECK(!lock_text(SETTING_CONTRAST) && row_is_usable(row(&app, SETTING_CONTRAST)));
    lock_setting(SETTING_CONTRAST, LOCK_BY_MODE);
    CHECK_TEXT(lock_text(SETTING_CONTRAST), "Not available in User mode");
    CHECK(!row_is_usable(row(&app, SETTING_CONTRAST)) && !row_is_usable(NULL));
    lock_setting(SETTING_BRIGHTNESS, LOCK_BY_MODE);
    lock_setting(SETTING_CROSSHAIR, LOCK_BY_MODE);
    send_hdr(&app, true);
    CHECK_TEXT(lock_text(SETTING_CONTRAST), "Locked while OS HDR is active");
    CHECK_TEXT(lock_text(SETTING_BRIGHTNESS), "Not available in User mode");
    CHECK_TEXT(lock_text(SETTING_CROSSHAIR), "Not available in User mode");
    send_hdr(&app, false);
    lock_setting(SETTING_MODE, LOCK_BY_MODE);
    CHECK_TEXT(lock_text(SETTING_CONTRAST), "Not available in this picture mode");
    lock_setting(SETTING_HDR, LOCK_BY_MODE);
    CHECK_TEXT(lock_text(SETTING_HDR), "No HDR signal detected — enable OS HDR first");
    lock_setting(SETTING_OSD_TIMEOUT, LOCK_UNEXPLAINED);
    CHECK_TEXT(lock_text(SETTING_OSD_TIMEOUT), "Not currently available");
    lock_setting(SETTING_PROXIMITY_TIMER, LOCK_NEEDS_DISTANCE);
    CHECK_TEXT(lock_text(SETTING_PROXIMITY_TIMER), "Turn on the detection distance first");
    lock_setting(SETTING_RED, LOCK_NEEDS_USER_TEMPERATURE);
    CHECK_TEXT(lock_text(SETTING_RED), "Set Color Temperature to User");

    // With --all-vcp a page also lists what the monitor lacks.
    static const Told SHADOWS = {SETTING_SHADOW_BOOST, 0, 0, LOCK_NONE};
    Event lacking = settings_event(0, GAMING_OLED, &SHADOWS, 1, false);
    lacking.settings.at[0].lack = LACK_CODE;
    tell(&app, lacking);
    const MonitorView *m = monitors_active(&app.monitors);
    const Row *shadows = &m->rows[SETTING_SHADOW_BOOST];
    char text[160], reason[LACK_TEXT];
    lack_text(LACK_CODE, shadows->state.setting, reason);
    CHECK(str_eqi(row_lock_text(m, shadows, false, text), reason)
          && text[0] == to_upper(reason[0]));
    CHECK(!monitors_row(&app.monitors, SETTING_SHADOW_BOOST) && !row_is_usable(shadows));
    app_stop(&app);
}

// Red, green and blue belong to the temperature "User". The monitor says so only later.
static void test_expected_gains(void) {
    static const Told PROART_ANSWERS[] = {{SETTING_COLOR_TEMP, 0x0B, 0, LOCK_NONE},
                                          {SETTING_RED, 100, 100, LOCK_NONE}};
    start_with_monitors(&app, 1);
    lock_setting(SETTING_GREEN, LOCK_BY_MODE);
    app_edit(&app, SETTING_COLOR_TEMP, 5);
    CHECK(row(&app, SETTING_RED)->state.now.lock == LOCK_NEEDS_USER_TEMPERATURE);
    CHECK(row(&app, SETTING_BLUE)->state.now.lock == LOCK_NEEDS_USER_TEMPERATURE);
    lock_setting(SETTING_GREEN, LOCK_BY_MODE);
    monitors_choose_user_temperature(&app.monitors);
    CHECK(latest(REQUEST_EDIT)->edit.edit.id == SETTING_COLOR_TEMP
          && latest(REQUEST_EDIT)->edit.edit.amount == 0x0B);
    CHECK(row(&app, SETTING_RED)->state.now.lock == LOCK_NONE);
    CHECK(row(&app, SETTING_GREEN)->state.now.lock == LOCK_BY_MODE); // it has another reason

    show_monitor(&app, "PA32UCG");
    tell(&app, settings_event(0, "PA32UCG", PROART_ANSWERS, COUNT(PROART_ANSWERS), true));
    app_edit(&app, SETTING_COLOR_TEMP, 5);
    CHECK(row(&app, SETTING_RED)->state.now.lock == LOCK_NONE);
    app_stop(&app);
}

// ---- what was changed

static void test_what_counts_as_changed(void) {
    start_with_monitors(&app, 1);
    MonitorsView *v = &app.monitors;
    const MonitorView *m = monitors_active(v);
    app_edit(&app, SETTING_BRIGHTNESS, 75);
    app_edit(&app, SETTING_VRR, 0);
    app_edit(&app, SETTING_VOLUME, 9); // never goes back
    CHECK(monitor_changes(v, m) == 2);
    tell(&app, (Event){.kind = EVENT_IDLE_DIMMED, .idle_dimmed = {.on = true}});
    CHECK(monitor_changes(v, m) == 1 && row_is_changed(v, m, row(&app, SETTING_VRR)));
    tell(&app, (Event){.kind = EVENT_IDLE_DIMMED});
    tell(&app, (Event){.kind = EVENT_COMPARING, .monitor = 0, .comparing = {.on = true}});
    CHECK(monitor_changes(v, m) == 0 && m->is_comparing && monitor_has_footer(v, m));
    tell(&app, (Event){.kind = EVENT_COMPARING, .monitor = 0});
    CHECK(monitor_changes(v, m) == 2);
    lock_setting(SETTING_VRR, LOCK_BY_MODE);
    CHECK(monitor_changes(v, m) == 1);
    monitors_compare(&app.monitors, true);
    CHECK(latest(REQUEST_COMPARE)->compare.on);
    app_stop(&app);
}

static void test_footer(void) {
    start_with_monitors(&app, 1);
    MonitorsView *v = &app.monitors;
    const MonitorView *m = monitors_active(v);
    CHECK(!monitor_has_footer(v, m));
    app_edit_and_keep(&app, SETTING_BRIGHTNESS, 60);
    answer(SETTING_BRIGHTNESS, 60, 100, service.last_number);
    CHECK(monitor_has_footer(v, m) && app_next_timeout(&app) == -1);
    answer(SETTING_BRIGHTNESS, 50, 100, service.last_number); // dragged back: it stays for a moment
    CHECK(monitor_has_footer(v, m) && app_next_timeout(&app) == 2500);
    pass(&app, 2499);
    CHECK(monitor_has_footer(v, m));
    app.redraw = false;
    pass(&app, 1);
    CHECK(!monitor_has_footer(v, m) && app.redraw && app_next_timeout(&app) == -1);

    // Keep: gone at once, also when something else is reported first.
    answer(SETTING_BRIGHTNESS, 60, 100, service.last_number);
    monitors_keep(&app.monitors);
    CHECK(requests_of(REQUEST_KEEP) == 1);
    answer(SETTING_CONTRAST, 50, 100, service.last_number - 1);
    CHECK(monitor_has_footer(v, m));
    answer(SETTING_BRIGHTNESS, 50, 100, service.last_number);
    CHECK(!monitor_has_footer(v, m));

    answer(SETTING_BRIGHTNESS, 60, 100, service.last_number);
    monitors_revert_all(&app.monitors);
    CHECK(requests_of(REQUEST_REVERT) == 1);
    app_edit(&app, SETTING_BRIGHTNESS, 55); // a new change, so the usual rules again
    app_update(&app);
    answer(SETTING_BRIGHTNESS, 50, 100, service.last_number);
    CHECK(monitor_has_footer(v, m));
    app_show_monitor(&app, 0);
    CHECK(!monitor_has_footer(v, m));
    app_stop(&app);
}

// ---- reports

static void test_reports(void) {
    start_with_monitors(&app, 1);
    monitors_ask(&app.monitors, REQUEST_DEVICE_REPORT);
    monitors_ask(&app.monitors, REQUEST_CHECK_FIRMWARE);
    monitors_ask(&app.monitors, REQUEST_COLOR_REPORT);
    monitors_ask(&app.monitors, REQUEST_CALIBRATE);
    CHECK(requests_of(REQUEST_DEVICE_REPORT) + requests_of(REQUEST_CHECK_FIRMWARE)
              + requests_of(REQUEST_COLOR_REPORT) + requests_of(REQUEST_CALIBRATE)
          == 4);
    tell(&app, (Event){.kind = EVENT_DEVICE_REPORT, .monitor = 0, .text = "all about it"});
    CHECK_TEXT(desktop_seen.clipboard, "all about it");
    CHECK_TEXT(app.toast.notice.text, "Support report copied to the clipboard");
    monitors_download_firmware(&app.monitors, "https://example.com/a.zip", "/tmp");
    CHECK_TEXT(latest(REQUEST_DOWNLOAD_FIRMWARE)->download_firmware.url,
               "https://example.com/a.zip");
    CHECK_TEXT(latest(REQUEST_DOWNLOAD_FIRMWARE)->download_firmware.folder, "/tmp");
    Event firmware = {.kind = EVENT_FIRMWARE, .monitor = 0};
    firmware.firmware = (FirmwareCheck){.model = str_dup(&firmware.arena, GAMING_OLED)};
    tell(&app, firmware);
    CHECK_TEXT(monitors_active(&app.monitors)->firmware->model, GAMING_OLED);

    const char *path = path_join(&arena, home, "report.html");
    app_say(&app, monitors_save_color_report(&app.monitors, "SERIAL1", path));
    CHECK_TEXT(app.toast.notice.text,
               "Failed to save report: the monitor is not connected any more");
    Event report = {.kind = EVENT_COLOR_REPORT, .monitor = 0};
    report.color_report = report_for(&report.arena, "SERIAL1");
    tell(&app, report);
    app_say(&app, monitors_save_color_report(&app.monitors, "SERIAL1", path));
    CHECK(path_exists(path) && str_starts(app.toast.notice.text, "Saved color report to "));
    app_say(&app, monitors_save_color_report(&app.monitors, "SERIAL1",
                                             path_join(&arena, path, "x.html")));
    CHECK(app.toast.notice.kind == NOTICE_ERROR
          && str_starts(app.toast.notice.text, "Failed to save report: "));
    app_stop(&app);
}

int main(void) {
    static void (*const TESTS[])(void) = {
        test_first_monitors,
        test_unplugging,
        test_lost_monitor,
        test_edit,
        test_dragging,
        test_another_mode,
        test_linked_brightness,
        test_locks,
        test_expected_gains,
        test_what_counts_as_changed,
        test_footer,
        test_reports,
    };
    home = use_private_home(&arena);
    for (size_t i = 0; i < COUNT(TESTS); i++) {
        begin_anew(&arena, home);
        TESTS[i]();
    }
    forget_requests();
    remove_folder(&arena, home);
    arena_release(&arena);
    return failures != 0;
}
