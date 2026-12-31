// The pages, the questions, the preferences and the window. Monitors are in app_monitors.c, and
// what runs by itself in app_automation.c. The service exists only as a list of requests, and says
// what the test says.
#include "app_alone.h"
#include "app/look.h"
#include "app/monitors_edit.h"
#include "base/config.h"

static App app;
static Arena arena;

// ---- pages

static void test_page_names(void) {
    static const char *const NAMES[PAGE_COUNT] = {
        "picture",   "color",  "gaming",   "oled",    "spatial",  "inputs",  "proart",
        "zenscreen", "system", "profiles", "hotkeys", "lightbar", "settings"};
    Page page;
    for (int i = 0; i < PAGE_COUNT; i++) {
        CHECK(page_named(NAMES[i], &page) && page == (Page)i);
        for (int j = 0; j < i; j++)
            CHECK(page_icon((Page)i) != page_icon((Page)j));
    }
    CHECK(page_named("oled-care", &page) && page == PAGE_OLED);
    CHECK(page_named(" Colour ", &page) && page == PAGE_COLOR);
    CHECK(!page_named("multiframe", &page) && !page_named("", &page) && !page_named(NULL, &page));
    CHECK(page_is_of_monitor(PAGE_SYSTEM) && !page_is_of_monitor(PAGE_PROFILES));
}

// Some names are the same in every language.
static void test_page_labels(void) {
    for (int l = 0; l < LANGUAGE_COUNT; l++) {
        int translated = 0;
        for (int p = 0; p < PAGE_COUNT; p++) {
            const char *label = page_label((Page)p, (Language)l);
            CHECK(!str_empty(label));
            translated += !str_eq(label, page_label((Page)p, LANGUAGE_EN));
        }
        CHECK(l == LANGUAGE_EN || translated * 10 >= PAGE_COUNT * 7);
    }
    CHECK_TEXT(page_label(PAGE_PICTURE, LANGUAGE_JA), "映像");
    CHECK_TEXT(page_label(PAGE_PREFERENCES, LANGUAGE_ZH_CN), "设置");
    CHECK_TEXT(page_label(PAGE_SHORTCUTS, LANGUAGE_EN), "HotKeys");
}

static void test_places_of_settings(void) {
    static const struct {
        SettingId id;
        Page page;
        const char *section;
    } PLACES[] = {
        {SETTING_BRIGHTNESS, PAGE_PICTURE, "Picture"},
        {SETTING_HDR, PAGE_PICTURE, "HDR"},
        {SETTING_RED, PAGE_COLOR, "Color"},
        {SETTING_VRR, PAGE_GAMING, "Gaming"},
        {SETTING_CROSSHAIR, PAGE_GAMING, "GamePlus"},
        {SETTING_SCREEN_MOVE, PAGE_OLED, "OLED Care"},
        {SETTING_SIDE_VIEW, PAGE_SPATIAL, "Spatial"},
        {SETTING_INPUT, PAGE_INPUTS, "Input"},
        {SETTING_KVM, PAGE_INPUTS, "Input"},
        {SETTING_PIP_LAYOUT, PAGE_INPUTS, "Picture in Picture"},
        {SETTING_VOLUME, PAGE_SYSTEM, "System"},
        {SETTING_OSD_TIMEOUT, PAGE_SYSTEM, "On-Screen Menu"},
        {SETTING_FIRMWARE, PAGE_SYSTEM, "About This Monitor"},
    };
    for (size_t i = 0; i < COUNT(PLACES); i++) {
        CHECK(setting_page(PLACES[i].id) == PLACES[i].page);
        CHECK_TEXT(setting_section(PLACES[i].id), PLACES[i].section);
    }
    CHECK(setting_is_hidden(SETTING_TABLE_VERSION) && setting_is_hidden(SETTING_OSD_KEYS));
    CHECK(!setting_is_hidden(SETTING_BRIGHTNESS));
}

static void test_which_pages_there_are(void) {
    static const Told PORTABLE_ANSWERS[] = {{SETTING_BRIGHTNESS, 50, 100, LOCK_NONE}};
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR, .page = "lightbar"});
    CHECK(!app_has_page(&app, PAGE_LIGHTBAR) && app.page == PAGE_LIGHTBAR);
    tell(&app, (Event){.kind = EVENT_LIGHTBAR});
    CHECK(app.page == PAGE_PICTURE);

    show_monitor(&app, GAMING_OLED);
    app_show_page(&app, PAGE_GAMING);
    CHECK(app.page == PAGE_GAMING && !app_has_page(&app, PAGE_GAMING));
    read_gaming(&app, 0);
    CHECK(app.page == PAGE_GAMING && app_has_page(&app, PAGE_GAMING));
    CHECK(app_has_page(&app, PAGE_OLED) && !app_has_page(&app, PAGE_INPUTS));
    CHECK(!app_has_page(&app, PAGE_PROART) && !app_has_page(&app, PAGE_ZENSCREEN)
          && !app_has_page(&app, PAGE_SPATIAL));

    show_monitor(&app, "MB16QHG");
    CHECK(app.page == PAGE_GAMING);
    tell(&app, settings_event(0, "MB16QHG", PORTABLE_ANSWERS, COUNT(PORTABLE_ANSWERS), true));
    CHECK(app.page == PAGE_PICTURE && app_has_page(&app, PAGE_ZENSCREEN));

    app_show_page(&app, PAGE_PROART);
    CHECK(app.page == PAGE_PROART);
    tell(&app, (Event){.kind = EVENT_DIAL});
    CHECK(app.page == PAGE_PICTURE);
    Event dial = {.kind = EVENT_DIAL};
    dial.dial = NEW(&dial.arena, DialInfo);
    tell(&app, dial);
    CHECK(app_has_page(&app, PAGE_PROART));
    show_monitor(&app, "PA32UCG");
    CHECK(app_has_page(&app, PAGE_PROART) && !app_has_page(&app, PAGE_ZENSCREEN));
    app_stop(&app);
}

// "Auto" follows the kind of monitor, the others do not.
static void test_theme(void) {
    static const struct {
        Theme theme;
        const char *model;
        PaletteName palette;
    } EXPECTED[] = {
        {THEME_AUTO, "XG27ACDMS", PALETTE_ROG},
        {THEME_AUTO, "PA32UCG", PALETTE_PROART},
        {THEME_AUTO, "VP299Q", PALETTE_STANDARD},
        {THEME_AUTO, "Unheard", PALETTE_STANDARD},
        {THEME_ROSE_PINE, "XG27ACDMS", PALETTE_ROSE_PINE},
        {THEME_ROSE_PINE_LIGHT, "PA32UCG", PALETTE_ROSE_PINE_LIGHT},
        {THEME_ROG, "PA32UCG", PALETTE_ROG},
        {THEME_STANDARD, "XG27ACDMS", PALETTE_STANDARD},
        {THEME_PROART, "XG27ACDMS", PALETTE_PROART},
    };
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    Preferences p = app.preferences;
    p.theme = THEME_AUTO;
    app_set_preferences(&app, &p);
    CHECK(app.palette == PALETTE_STANDARD);
    for (size_t i = 0; i < COUNT(EXPECTED); i++) {
        show_monitor(&app, EXPECTED[i].model);
        p.theme = EXPECTED[i].theme;
        app_set_preferences(&app, &p);
        CHECK(app.palette == EXPECTED[i].palette);
    }
    app_stop(&app);
}

// ---- questions

static void test_questions(void) {
    static const Told RESET = {SETTING_RESET, 0, 0, LOCK_NONE};
    start_with_monitors(&app, 2);
    const Question *q = &app.question;
    app_edit(&app, SETTING_POWER, 5);
    CHECK(q->is_shown && service.count == 0 && value_shown(&app, SETTING_POWER) == 1);
    CHECK_TEXT(q->title, "Power: Off?");
    CHECK_TEXT(q->body, "The monitor may stop answering until you press its power button.");
    CHECK_TEXT(q->button, "Power Off");
    app_dismiss(&app);
    CHECK(!q->is_shown);
    app_go_ahead(&app); // there is nothing to go ahead with
    CHECK(service.count == 0);
    app_edit(&app, SETTING_POWER, 1);
    CHECK_TEXT(q->button, "Apply Power Mode");
    app_edit(&app, SETTING_POWER, 4);
    CHECK_TEXT(q->button, "Enter Standby");
    app_go_ahead(&app);
    CHECK(!q->is_shown && latest(REQUEST_EDIT)->edit.edit.force
          && latest(REQUEST_EDIT)->edit.edit.amount == 4);

    app_edit(&app, SETTING_PIXEL_CLEANING, 1);
    CHECK_TEXT(q->button, "Start 6-min Cleaning");
    app_dismiss(&app);
    forget_requests();
    tell(&app, settings_event(0, GAMING_OLED, &RESET, 1, false));
    app_edit(&app, SETTING_RESET, 1);
    CHECK_TEXT(q->button, "Reset Mode");

    app_show_monitor(&app, 0); // the same one
    CHECK(q->is_shown);
    app_show_monitor(&app,
                     1); // a second start or a shortcut may do this while the question is open
    CHECK(!q->is_shown);
    forget_requests();
    monitors_standby(&app.monitors);
    CHECK(!q->is_shown && latest(REQUEST_EDIT)->edit.edit.amount == 4
          && latest(REQUEST_EDIT)->edit.edit.force);
    app_stop(&app);
}

static void test_leaving(void) {
    start_with_monitors(&app, 1);
    app_edit(&app, SETTING_BRIGHTNESS, 33);
    app.show_window = false;
    app_leave(&app);
    CHECK(!app.quit && app.leaving == LEAVING_ASKED && app.show_window);
    app_dismiss(&app);
    CHECK(app.leaving == LEAVING_NOT);
    app_leave(&app);
    app_leave_and_revert(&app);
    CHECK(app.leaving == LEAVING_REVERTING && requests_of(REQUEST_REVERT_AND_QUIT) == 1);
    app_dismiss(&app); // it is under way
    CHECK(app.leaving == LEAVING_REVERTING && !app.quit);
    tell(&app, (Event){.kind = EVENT_READY_TO_QUIT});
    CHECK(app.quit);
    app_stop(&app);

    start_with_monitors(&app, 1);
    app_edit(&app, SETTING_BRIGHTNESS, 33);
    app_leave(&app);
    app_leave_and_keep(&app);
    CHECK(app.quit);
    app_stop(&app);
    start_with_monitors(&app, 1);
    app_leave(&app);
    CHECK(app.quit);
    app_stop(&app);
}

// The edited values are only in the service then, and the monitor has the saved ones.
static void test_leaving_while_comparing(void) {
    static const Event COMPARING = {.kind = EVENT_COMPARING, .comparing = {.on = true}};
    for (int keep = 0; keep < 2; keep++) {
        start_with_monitors(&app, 2);
        tell(&app, COMPARING);
        app_leave(&app);
        CHECK(!app.quit && app.leaving == LEAVING_ASKED);
        if (keep)
            app_leave_and_keep(&app);
        else
            app_leave_and_revert(&app);
        app_stop(&app);
        CHECK(requests_of(REQUEST_COMPARE) == (size_t)keep);
        if (keep) CHECK(!latest(REQUEST_COMPARE)->compare.on);
    }
}

// A monitor that takes for ever to answer must not keep the program from ending.
static void test_leaving_takes_too_long(void) {
    start_with_monitors(&app, 1);
    app_edit(&app, SETTING_BRIGHTNESS, 33);
    app_leave(&app);
    app_leave_and_revert(&app);
    pass(&app, 1000);
    CHECK(app_next_timeout(&app) == 29000);
    pass(&app, 28999);
    CHECK(!app.quit);
    pass(&app, 1);
    CHECK(app.quit);
    app_stop(&app);
}

// The window is closed while it asks whether to keep the changes. Later it opens again without the
// question.
static void test_closing_instead_of_an_answer(void) {
    start_with_monitors(&app, 1);
    app_window_shown(&app, true);
    app_edit(&app, SETTING_BRIGHTNESS, 33);
    app_leave(&app);
    app_window_shown(&app, false);
    CHECK(app.leaving == LEAVING_NOT && !app.quit);
    app_leave(&app); // from the tray: it asks once more
    CHECK(app.leaving == LEAVING_ASKED && app.show_window);
    app_leave_and_revert(&app);
    app_window_shown(&app, false); // that goes on without the window
    CHECK(app.leaving == LEAVING_REVERTING);
    app_stop(&app);
}

static void test_messages(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    Event e = {.kind = EVENT_MESSAGE, .message = {.text = "Applied profile \"Night\""}};
    tell(&app, e);
    const Notice *shown = &app.toast.notice;
    CHECK(shown->kind == NOTICE_DONE && !shown->undo);
    CHECK_TEXT(shown->text, "Applied profile \"Night\"");
    CHECK(app_next_timeout(&app) == 4000);
    pass(&app, 4000);
    CHECK(!shown->kind && app_next_timeout(&app) == -1);
    e.message.is_error = true;
    tell(&app, e);
    CHECK(shown->kind == NOTICE_ERROR && app_next_timeout(&app) == 8000);
    app_stop(&app);
}

// ---- the preferences and the window

static void test_preferences(void) {
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR, .hidden = true});
    CHECK(!app.show_window);
    Preferences p = app.preferences;
    app_set_preferences(&app, &p);
    CHECK(service.count == 0); // they are as before
    p.idle_dim_minutes = 15;
    app_set_preferences(&app, &p);
    CHECK(latest(REQUEST_PREFERENCES)->preferences.idle_dim_minutes == 15);
    CHECK(preferences_load().idle_dim_minutes == 15);
    const char *file = config_path(&arena, "settings.json");
    CHECK(remove_file(file) && make_dirs(file, NULL)); // so it can't be written
    p.idle_dim_minutes = 5;
    app_set_preferences(&app, &p);
    CHECK(str_starts(app.toast.notice.text, "Couldn't save settings: "));
    CHECK(requests_of(REQUEST_PREFERENCES) == 2);
    app_stop(&app);
}

// The app and the monitor's own menu, in both directions.
static void test_language(void) {
    static const Told BRAZILIAN = {SETTING_LANGUAGE, 14, 0, LOCK_NONE};
    start_with_monitors(&app, 1);
    app_set_language(&app, LANGUAGE_FR);
    CHECK(preferences_load().language == LANGUAGE_FR && requests_of(REQUEST_EDIT) == 0);
    tell(&app, settings_event(0, GAMING_OLED, &BRAZILIAN, 1, true));
    CHECK(app.preferences.language == LANGUAGE_FR);
    app.preferences.sync_osd_language = true;
    app_set_language(&app, LANGUAGE_DE);
    CHECK(latest(REQUEST_EDIT)->edit.edit.id == SETTING_LANGUAGE
          && latest(REQUEST_EDIT)->edit.edit.amount == 4);
    tell(&app, settings_event(0, GAMING_OLED, &BRAZILIAN, 1, true));
    CHECK(app.preferences.language == LANGUAGE_PT);
    app_stop(&app);
}

static void test_window(void) {
    start_with_monitors(&app, 1);
    app_window_shown(&app, true);
    CHECK(app.window_is_open && !app.show_window && requests_of(REQUEST_LIST_PROGRAMS) == 1);
    app_show_page(&app, PAGE_PROFILES);
    app_edit(&app, SETTING_POWER, 5);
    app.redraw = false;
    app_window_shown(&app, false); // it opens again on the first page, without an old question
    CHECK(app.redraw && !app.window_is_open);
    CHECK(app.page == PAGE_PICTURE && !app.question.is_shown);

    Event second_start = {.kind = EVENT_SHOW, .show = {.monitor = NO_MONITOR, .page = "hotkeys"}};
    tell(&app, second_start);
    CHECK(app.show_window && app.page == PAGE_SHORTCUTS && app.monitors.active == 0);
    app_stop(&app);
}

// A second start names a tab. The handles are others once a monitor has gone for good.
static void test_second_start_with_a_tab(void) {
    static const char *const MODELS[] = {NULL, GAMING_OLED, GAMING_OLED};
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    tell(&app, monitors_event(MODELS, COUNT(MODELS)));
    CHECK(app.monitors.active == 1);
    tell(&app, (Event){.kind = EVENT_SHOW, .show = {.monitor = 1}});
    CHECK(app.monitors.active == 2);
    tell(&app, (Event){.kind = EVENT_SHOW, .show = {.monitor = 0}});
    CHECK(app.monitors.active == 1);
    tell(&app, (Event){.kind = EVENT_SHOW, .show = {.monitor = 2}}); // there are two
    CHECK(app.monitors.active == 1);
    app_stop(&app);
}

static void test_target_mode(void) {
    start_with_monitors(&app, 1);
    send_hdr(&app, false);
    CHECK(!desktop_seen.has_veil);
    Preferences p = app.preferences;
    p.target_mode = true;
    app_set_preferences(&app, &p);
    CHECK(desktop_seen.has_veil && desktop_seen.veil.x == 10 && desktop_seen.veil.h == 200);
    int calls = desktop_seen.veil_calls;
    read_gaming(&app, 0); // nothing about the screen, so it is left alone
    app_show_page(&app, PAGE_OLED);
    CHECK(desktop_seen.veil_calls == calls);
    number_the_screens(&app.computer, app.palette);
    CHECK(desktop_seen.badges == 1);
    show_monitor(&app, "PA32UCG"); // no OLED
    CHECK(!desktop_seen.has_veil && desktop_seen.veil_calls == calls + 1);
    show_monitor(&app, GAMING_OLED);
    CHECK(desktop_seen.has_veil);
    app_stop(&app);
    CHECK(!desktop_seen.has_veil);
}

int main(void) {
    static void (*const TESTS[])(void) = {
        test_page_names,
        test_page_labels,
        test_places_of_settings,
        test_which_pages_there_are,
        test_theme,
        test_questions,
        test_leaving,
        test_leaving_while_comparing,
        test_leaving_takes_too_long,
        test_closing_instead_of_an_answer,
        test_messages,
        test_preferences,
        test_language,
        test_window,
        test_second_start_with_a_tab,
        test_target_mode,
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
