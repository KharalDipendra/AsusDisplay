// The menu of the tray icon: what is in it, and that an item does what it said when the person
// opened the menu, whatever has happened since. As in app.c, the service exists only as a list of
// requests; the tray remembers the last menu.
#include "app_alone.h"
#include "app/tray_menu.h"

static App app;
static Arena arena;
static TrayMenu menu;

// ---- the tray

static struct {
    TrayItem items[256];
    size_t count;
    TrayText text;
    int times;
} tray;

u32 *app_icon(Arena *a, int size) {
    return NEW_ARRAY(a, u32, size * size);
}
bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count) {
    (void)argb, (void)size;
    CHECK(count <= COUNT(tray.items));
    tray.count = MIN(count, COUNT(tray.items));
    memcpy(tray.items, items, tray.count * sizeof *items);
    tray.text = text;
    tray.times++;
    return true;
}
void tray_hide(void) {
    tray.count = 0;
}

// The item with that label, inside the submenu `parent`, or at the top when that is NULL.
static const TrayItem *item(const char *parent, const char *label) {
    static const TrayItem NONE = {.label = ""};
    const char *inside = NULL;
    for (size_t i = 0; i < tray.count; i++) {
        const TrayItem *it = &tray.items[i];
        if (it->depth == 0) inside = it->label;
        if ((it->depth == 0) == !parent && (!parent || str_eq(inside, parent))
            && str_eq(it->label, label))
            return it;
    }
    printf("no item %s\n", label);
    failures++;
    return &NONE;
}
static bool has_item(const char *label) {
    for (size_t i = 0; i < tray.count; i++)
        if (str_eq(tray.items[i].label, label)) return true;
    return false;
}

static void open_menu(void) {
    tray_menu_update(&menu, &app);
}
// The app shows its new state in the tray before the person clicks, as it does all the time.
static bool choose(int id) {
    tray_menu_update(&menu, &app);
    return tray_menu_chosen(&app, id);
}
static void stop(void) {
    app_stop(&app);
    tray_menu_release(&menu);
    CHECK(!tray.count);
}

static void tell_profiles(const char *const *names, size_t count) {
    Event e = {.kind = EVENT_PROFILES};
    e.profiles.at = NEW_ARRAY(&e.arena, Profile, count);
    e.profiles.count = count;
    for (size_t i = 0; i < count; i++)
        e.profiles.at[i].name = str_dup(&e.arena, names[i]);
    tell(&app, e);
}
static void tell_lightbar(bool on) {
    Event e = {.kind = EVENT_LIGHTBAR};
    e.lightbar = NEW(&e.arena, LightbarInfo);
    e.lightbar->state.zones = (LightbarZones){.front_on = on, .brightness = 50};
    tell(&app, e);
}

// ---- what is in it

// The system knows an item by its id, so no two may have the same, lines included.
static void test_ids(void) {
    static const char *const PROFILES[] = {"Day", "Night", "Film", "Größe", "a", "b", "ab", "ba"};
    start_with_monitors(&app, 2);
    tell_profiles(PROFILES, COUNT(PROFILES));
    tell_lightbar(true);
    open_menu();
    CHECK(tray.count > 40);
    for (size_t i = 0; i < tray.count; i++) {
        CHECK(tray.items[i].id > 0);
        for (size_t j = 0; j < i; j++)
            CHECK(tray.items[i].id != tray.items[j].id);
    }
    stop();
}

static void test_marks(void) {
    static const Told SIXTY = {SETTING_BRIGHTNESS, 60, 100, LOCK_NONE};
    static const Told LOCKED = {SETTING_BRIGHTNESS, 60, 100, LOCK_BY_MODE};
    app_start(&app, &(AppOptions){.monitor = NO_MONITOR});
    open_menu();
    CHECK(item(NULL, "AsusDisplay — No monitor detected")->disabled);
    CHECK(!has_item("Screen Standby") && !has_item("Select Monitor") && !has_item("Light Bar"));
    stop();

    start_with_monitors(&app, 1);
    tell(&app, settings_event(0, GAMING_OLED, &SIXTY, 1, false));
    open_menu();
    CHECK(item("Brightness", "60%")->checked && !item("Brightness", "80%")->checked);
    CHECK(!has_item("Select Monitor") && !has_item("Saved Profiles"));
    CHECK_TEXT(tray.text.title, "ASUS XG27ACDMS — 60%");
    tell(&app, settings_event(0, GAMING_OLED, &LOCKED, 1, false));
    open_menu();
    CHECK(!item("Brightness", "60%")->checked);
    CHECK_TEXT(tray.text.title, "ASUS XG27ACDMS");

    // Without a signal the monitor reports a mode that nobody can choose.
    static const Told NO_SIGNAL = {SETTING_HDR, NO_HDR_SIGNAL, 0, LOCK_NONE};
    tell(&app, settings_event(0, GAMING_OLED, &NO_SIGNAL, 1, false));
    open_menu();
    size_t marked = 0;
    for (const TrayItem *it = item(NULL, "HDR Mode") + 1; it->depth; it++)
        marked += it->checked;
    CHECK(!marked);

    int times = tray.times;
    open_menu();
    CHECK(tray.times == times); // nothing to say, so the system is left alone
    stop();
}

// ---- choosing

static void test_choosing(void) {
    static const Told TWENTY_STEPS = {SETTING_BRIGHTNESS, 10, 20, LOCK_NONE};
    static const char *const PROFILES[] = {"Day", "Night"};
    start_with_monitors(&app, 1);
    tell(&app, settings_event(0, GAMING_OLED, &TWENTY_STEPS, 1, false));
    tell_profiles(PROFILES, COUNT(PROFILES));
    tell_lightbar(true);
    open_menu();
    CHECK(choose(item(NULL, "Open / Hide AsusDisplay")->id));
    CHECK(!choose(item(NULL, "Brightness")->id) && !choose(0) && !choose(-1) && !choose(99999));
    CHECK(service.count == 0);

    choose(item("Brightness", "60%")->id);
    const Edit *edit = &latest(REQUEST_EDIT)->edit.edit;
    CHECK(edit->id == SETTING_BRIGHTNESS && edit->amount == 12 && latest(REQUEST_EDIT)->edit.keep);
    choose(item("Brightness", "-10%")->id);
    edit = &latest(REQUEST_EDIT)->edit.edit;
    CHECK(edit->kind == EDIT_STEP && edit->amount == -2);
    tray_menu_scrolled(&app, 1);
    CHECK(latest(REQUEST_EDIT)->edit.edit.amount == 1);
    const Row *mode = monitors_row(&app.monitors, SETTING_MODE);
    const Choice *last = row_choices(mode).at[row_choices(mode).count - 1];
    choose(item("Picture Mode", last->label)->id);
    edit = &latest(REQUEST_EDIT)->edit.edit;
    CHECK(edit->id == SETTING_MODE && edit->amount == last->value);

    choose(item("Saved Profiles", "Night")->id);
    CHECK_TEXT(latest(REQUEST_APPLY_PROFILE)->profile.name, "Night");
    CHECK(latest(REQUEST_APPLY_PROFILE)->profile.keep);
    choose(item("Light Bar", "10%")->id);
    CHECK(latest(REQUEST_LIGHTBAR_BRIGHTNESS)->lightbar_brightness.percent == 10);
    choose(item("Light Bar", "Light Bar Power")->id);
    CHECK(!latest(REQUEST_LIGHTBAR_POWER)->lightbar_power.on);
    choose(item(NULL, "Screen Standby")->id);
    CHECK(latest(REQUEST_EDIT)->edit.edit.id == SETTING_POWER);
    choose(item(NULL, "Rescan Monitors")->id);
    CHECK(requests_of(REQUEST_FIND_MONITORS) == 1);
    choose(item(NULL, "Quit AsusDisplay")->id);
    CHECK(app.quit || app.leaving == LEAVING_ASKED);
    stop();
}

// The menu stays open for as long as the person likes. Meanwhile a profile comes in front of the
// others, a light bar goes, or another monitor becomes the active one.
static void test_menu_that_is_old(void) {
    static const char *const BEFORE[] = {"Night"}, *const AFTER[] = {"Day", "Evening", "Night"};
    start_with_monitors(&app, 2);
    tell_profiles(BEFORE, COUNT(BEFORE));
    tell_lightbar(false);
    open_menu();
    int night = item("Saved Profiles", "Night")->id, standby = item(NULL, "Screen Standby")->id,
        quit = item(NULL, "Quit AsusDisplay")->id, dark = item("Brightness", "0%")->id,
        power = item("Light Bar", "Light Bar Power")->id;

    tell_profiles(AFTER, COUNT(AFTER));
    choose(night);
    CHECK_TEXT(latest(REQUEST_APPLY_PROFILE)->profile.name, "Night");
    tell_lightbar(true); // it was chosen to go on, not to be switched
    choose(power);
    CHECK(latest(REQUEST_LIGHTBAR_POWER)->lightbar_power.on);
    tell(&app, (Event){.kind = EVENT_LIGHTBAR});
    tell_profiles(NULL, 0);
    forget_requests();
    choose(night); // it is gone
    choose(power);
    CHECK(service.count == 0);

    app_show_monitor(&app, 1);
    forget_requests();
    choose(standby); // it was about the other monitor
    choose(dark);
    CHECK(service.count == 0);
    choose(quit);
    CHECK(app.quit);
    stop();
}

int main(void) {
    static void (*const TESTS[])(void) = {
        test_ids,
        test_marks,
        test_choosing,
        test_menu_that_is_old,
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
