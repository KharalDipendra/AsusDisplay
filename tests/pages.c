// Draws every page of the app without a window, with made-up views: each kind of monitor, without
// any monitor, with locked and missing settings, with a dialog on top, in a narrow window.
//
// Two things on one page must not share an id: a click on one would press the other as well. Also
// checks what is left without a monitor and after closing the window.
//
// `pages FOLDER` writes the pictures there, to compare them with those of another version.
#include "app/pages/pages.h"
#include "monitor/catalog.h"
#include "ui/run.h"
#include "ui/ui_state.h" // to look at what can be clicked
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// High enough for the longest page.
enum { WIDE = 1060, NARROW = 820, HEIGHT = 3400 };
enum { CLICKS_MIN = 20 };

static int failures;
static Arena arena;
static u32 *pixels;
static Ui *ui;
static const char *folder;

// ---- made-up monitors

// Setting by setting, a different one is on, missing or changed.
static bool is_every(const Setting *s, size_t nth) {
    return strlen(setting_key(s->id)) % nth == 0;
}

static Vcp usual_value(const Setting *s) {
    switch (s->kind) {
    case SLIDER: return (Vcp){.max = setting_raw(s, 100), .current = setting_raw(s, 50)};
    case SWITCH: return (Vcp){.max = 0xFFFF, .current = is_every(s, 2) ? s->mask : 0};
    case CHOICE: {
        const Choice *second = &s->choices[s->choice_count > 1];
        return (Vcp){.max = 100, .current = setting_raw(s, second->value)};
    }
    case ACTION:
    case INFO: break;
    }
    return (Vcp){.max = 0x0201, .current = 2};
}

static Row usual_row(const Setting *s) {
    Row r = {.state = {.setting = s, .now = reading_from(s, usual_value(s))}};
    memset(r.state.offered, 0xFF, sizeof r.state.offered);
    if (setting_group(s->id) == GROUP_PICTURE && (s->kind == SLIDER || s->kind == SWITCH)) {
        r.state.has_base = true;
        r.state.base = is_every(s, 3) ? 0 : r.state.now.value;
    }
    return r;
}

static MonitorView *made_up_monitor(MonitorHandle handle, const char *model) {
    const Setting *settings[SETTING_COUNT];
    MonitorView *m = NEW(&arena, MonitorView);
    m->info = (MonitorInfo){.handle = handle,
                            .id = "a",
                            .connector = "DP-1",
                            .serial = "S1",
                            .model = model_from_name(model)};
    m->is_read = true;
    catalog_settings(&m->info.model, LAYOUT_NEW, settings);
    for (SettingId id = 0; id < SETTING_COUNT; id++)
        if (settings[id]) m->rows[id] = usual_row(settings[id]);
    return m;
}

typedef enum { ALL_USUAL, ALL_LOCKED, SOME_MISSING } Trouble;

static void trouble_row(Row *r, Trouble trouble) {
    const Setting *s = r->state.setting;
    if (!s) return;
    bool is_gain = s->id == SETTING_RED || s->id == SETTING_GREEN || s->id == SETTING_BLUE;
    if (trouble == SOME_MISSING && is_every(s, 5)) r->state.lack = LACK_CODE;
    if (trouble != ALL_LOCKED) return;
    if (is_gain)
        r->state.now.lock = LOCK_NEEDS_USER_TEMPERATURE;
    else if (s->kind != INFO)
        r->state.now = reading_from(s, (Vcp){0xFEFE, 0xFEFE});
}

// ---- the rest of the app

static void make_up_automation(App *a) {
    static Profile profiles[] = {{.name = "Day", .model = "PG27AQDM"},
                                 {.name = "Night", .model = "PG27AQDM"}};
    static ScheduleEntry entries[] = {
        {.id = "1", .name = "Day", .hour = 7, .brightness = 80, .enabled = true},
        {.id = "2", .name = "Night", .hour = 21, .profile = "Night", .brightness = -1}};
    static ProgramRule rules[] = {
        {.id = "1", .name = "mpv", .process = "mpv", .mode = 1, .enabled = true},
        {.id = "2",
         .name = "cs2",
         .process = "cs2",
         .profile = "Day",
         .mode = -1,
         .monitor = "PG27AQDM"}};
    static InstalledApp programs[] = {{"Player", "mpv"}, {"Game", "cs2"}};
    a->profiles.list = (Profiles){profiles, COUNT(profiles)};
    a->schedule = (ScheduleView){.plan = {.enabled = true, .at = entries, .count = COUNT(entries)},
                                 .active = "Day (07:00)"};
    a->program_rules = (ProgramRulesView){
        .rules = {.enabled = true, .default_mode = KEEP_MODE, .at = rules, .count = COUNT(rules)},
        .programs = programs,
        .program_count = COUNT(programs)};
    a->battery.options = (BatteryOptions){
        .dim_when_low = true, .dim_threshold = 20, .power_out_threshold = 40};
    a->shortcuts.wanted = shortcuts_defaults();
    a->shortcuts.wanted.enabled = true;
    // Two with the same keys.
    a->shortcuts.wanted.at[1].keys = a->shortcuts.wanted.at[0].keys;
}

static LightbarRules made_up_lightbar_rules(void) {
    static LightbarProgram programs[] = {{"mpv", "Cinema", true}, {"cs2", "Game", true}};
    static LightbarSlot slots[] = {
        {.start_hour = 21, .end_hour = 7, .preset = "Night", .enabled = true},
        {.start_hour = 7, .end_hour = 21, .preset = "Day", .enabled = true}};
    return (LightbarRules){.trigger = BAR_BY_TIME,
                           .programs = programs,
                           .slots = slots,
                           .program_count = COUNT(programs),
                           .slot_count = COUNT(slots)};
}

static LightbarView made_up_lightbar(void) {
    LightbarInfo *bar = NEW(&arena, LightbarInfo);
    *bar = (LightbarInfo){.count = 1,
                          .state = {.overpower = true, .zones = lightbar_default_zones()},
                          .presets = lightbar_default_presets(&arena)};
    bar->active_preset = bar->presets.at[0].name;
    return (LightbarView){.is_known = true, .bar = bar, .rules = made_up_lightbar_rules()};
}

static ComputerView made_up_computer(void) {
    static OsDisplay display = {
        .id = "a", .width = 2560, .height = 1440, .refresh_hz = 240, .hdr_supported = true};
    static const char *const color_profiles[] = {"/usr/share/color/ASUS PA32.icc", "/tmp/b.icm"};
    return (ComputerView){.info = {.displays = &display, .display_count = 1},
                          .color_profiles = color_profiles,
                          .color_profile_count = COUNT(color_profiles)};
}

static const ColorReport REPORT = {.model = "PA32UCXR",
                                   .serial = "S1",
                                   .date = "2025-01-02",
                                   .color_meter = "CA-410",
                                   .srgb_gamma = 2.2,
                                   .srgb_coverage = 99.87,
                                   .srgb_cct = 6480,
                                   .delta_e_count = 40,
                                   .delta_e_avg = 0.61,
                                   .delta_e_max = 1.23,
                                   .gamut_pass = true,
                                   .cct_pass = true};

static App made_up_app(const char *const *models, size_t count) {
    static MonitorHandle present[5];
    static DialInfo dial = {.mode = DIAL_OSD, .has_firmware = true, .firmware = "1.2"};
    App a = {.lightbar = made_up_lightbar(),
             .dial = {.is_known = true, .info = &dial},
             .computer = made_up_computer(),
             .preferences = preferences_defaults(),
             .pages = (1u << PAGE_COUNT) - 1};
    make_up_automation(&a);
    a.monitors.active = count ? 0 : NO_MONITOR;
    a.monitors.at = NEW_ARRAY(&arena, MonitorView *, count + 1);
    a.monitors.present = present;
    a.monitors.count = a.monitors.handle_count = count;
    for (size_t i = 0; i < count; i++) {
        present[i] = (MonitorHandle)i;
        a.monitors.at[i] = made_up_monitor(present[i], models[i]);
    }
    return a;
}

// ---- drawing and looking

static void draw_until_idle(App *a, int width) {
    static Drafts drafts;
    drafts = DRAFTS_AT_START;
    ui_repaint(ui);
    for (int i = 0; i < 10 && ui_needs_frame(ui); i++) {
        ui_frame_begin(ui, width, HEIGHT, 1);
        draw_app(ui, a, &drafts, false);
        ui_frame_end(ui, pixels, width);
    }
}

static void save_picture(const char *scene, Page page, int width) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s-%02d.ppm", folder, scene, page);
    FILE *file = fopen(path, "wb");
    if (!file) {
        printf("cannot write %s\n", path);
        failures++;
        return;
    }
    fprintf(file, "P6 %d %d 255\n", width, HEIGHT);
    for (int i = 0; i < width * HEIGHT; i++) {
        u32 p = pixels[i];
        fwrite((u8[]){(u8)(p >> 16), (u8)(p >> 8), (u8)p}, 1, 3, file);
    }
    fclose(file);
}

static void check_ids(const char *scene, Page page) {
    const Hits *hits = &ui->hits;
    for (size_t i = 0; i < hits->count; i++) {
        for (size_t k = 0; k < i; k++) {
            if (!hits->at[i].id || hits->at[i].id != hits->at[k].id) continue;
            printf("%s, page %d: the same id at %d,%d and %d,%d\n", scene, page, hits->at[k].at.x,
                   hits->at[k].at.y, hits->at[i].at.x, hits->at[i].at.y);
            failures++;
        }
    }
}

// Returns how much there is to click.
static size_t draw_page(App *a, const char *scene, Page page, int width) {
    a->page = page;
    draw_until_idle(a, width);
    check_ids(scene, page);
    if (folder) save_picture(scene, page, width);
    return ui->hits.count;
}

static void draw_all_pages(App *a, const char *scene, int width) {
    for (Page page = 0; page < PAGE_COUNT; page++) {
        if (draw_page(a, scene, page, width) >= CLICKS_MIN) continue;
        printf("%s, page %d: hardly anything to click\n", scene, page);
        failures++;
    }
}

// ---- scenes

static void check_kinds_of_monitors(void) {
    static const char *const models[] = {"PG27AQDM", "PA32UCXR", "MB16AHP", "R1_D", "PG27AQDM"};
    static const char *const scenes[] = {"gaming", "proart", "portable", "dock", "twin"};
    App a = made_up_app(models, COUNT(models));
    a.monitors.at[1]->report = &REPORT;
    for (size_t i = 0; i < COUNT(models); i++) {
        a.monitors.active = (MonitorHandle)i;
        a.lightbar.rules.trigger = i % 2 ? BAR_BY_PROGRAM : BAR_BY_TIME;
        draw_all_pages(&a, scenes[i], WIDE);
    }
    draw_all_pages(&a, "narrow", NARROW);
}

static void check_trouble(void) {
    static const char *const models[] = {"XG27UCDMG", "PA32UCXR"};
    static const struct {
        const char *scene;
        Trouble trouble;
    } scenes[] = {{"locked", ALL_LOCKED}, {"missing", SOME_MISSING}};
    for (size_t i = 0; i < COUNT(scenes); i++) {
        App a = made_up_app(models, 1 + i);
        MonitorView *m = a.monitors.at[i];
        a.monitors.active = (MonitorHandle)i;
        a.schedule.plan.enabled = a.program_rules.rules.enabled = false;
        a.shortcuts.wanted.enabled = false;
        a.lightbar.rules.trigger = BAR_BY_HAND;
        m->is_changing_mode = true;
        for (SettingId id = 0; id < SETTING_COUNT; id++)
            trouble_row(&m->rows[id], scenes[i].trouble);
        draw_all_pages(&a, scenes[i].scene, WIDE);
    }
}

static void check_dialogs(void) {
    static const char *const models[] = {"PG27AQDM"};
    App a = made_up_app(models, COUNT(models));
    a.toast.notice = notice_with_undo(UNDO_DELETED_PROFILE, "Deleted profile Night");
    draw_page(&a, "undo", PAGE_PICTURE, WIDE);
    a.toast.notice = notice_error("It did not answer");
    draw_page(&a, "error", PAGE_PROFILES, WIDE);
    a.question = (Question){
        .is_shown = true, .title = "Turn it off?", .body = "Really.", .button = "Turn off"};
    draw_page(&a, "question", PAGE_SYSTEM, WIDE);
    a.question.is_shown = false;
    a.leaving = LEAVING_ASKED;
    draw_page(&a, "leaving", PAGE_PICTURE, WIDE);
    a.leaving = LEAVING_REVERTING;
    draw_page(&a, "reverting", PAGE_PICTURE, WIDE);
    a.leaving = LEAVING_NOT;
    a.monitors.at[0]->is_comparing = true;
    draw_page(&a, "comparing", PAGE_PICTURE, WIDE);
}

static void check_new_version(void) {
    static const char *const models[] = {"PG27AQDM"};
    App a = made_up_app(models, COUNT(models));
    a.update = (UpdateView){.is_known = true,
                            .info = {.current = "1.2.1",
                                     .latest = "1.3.0",
                                     .tag = "v1.3.0",
                                     .available = true,
                                     .release_url = "https://example.org",
                                     .kind = INSTALL_PACKAGE_MANAGER}};
    draw_page(&a, "update-by-hand", PAGE_PREFERENCES, WIDE);
    a.update.info.kind = INSTALL_DEB;
    a.update.info.asset_url = "https://example.org/a.deb";
    draw_page(&a, "update", PAGE_PREFERENCES, WIDE);
    snprintf(a.update.progress, sizeof a.update.progress, "Downloading 1.3.0…");
    draw_page(&a, "updating", PAGE_PREFERENCES, WIDE);
}

static void check_nothing_to_show(void) {
    static const char *const models[] = {"PG27AQDM"};
    App a = made_up_app(models, COUNT(models));
    a.monitors.at[0]->is_read = false;
    draw_page(&a, "unread", PAGE_PICTURE, WIDE);
    a.monitors.at[0]->is_lost = true;
    draw_page(&a, "lost", PAGE_SYSTEM, WIDE);

    App without = made_up_app(NULL, 0);
    without.profiles = (ProfilesView){0};
    without.schedule = (ScheduleView){0};
    without.program_rules = (ProgramRulesView){0};
    without.battery = (BatteryView){0};
    without.shortcuts.wanted = shortcuts_defaults();
    without.lightbar = (LightbarView){.is_known = true};
    without.dial = (DialView){.is_known = true};
    without.computer = (ComputerView){.starts_at_sign_in = true};
    for (Page page = 0; page < PAGE_COUNT; page++)
        draw_page(&without, "without", page, WIDE);
    without.monitors.is_searching = true;
    draw_page(&without, "searching", PAGE_PICTURE, WIDE);

    // The sidebar must still offer the Picture page, or nobody finds the way back to "Rescan".
    without.pages = 1u << PAGE_PREFERENCES;
    size_t clicks = draw_page(&without, "only-preferences", PAGE_PREFERENCES, WIDE);
    without.pages |= 1u << PAGE_PICTURE;
    if (draw_page(&without, "with-picture", PAGE_PREFERENCES, WIDE) == clicks + 1) return;
    printf("no monitor: the Picture page cannot be opened\n");
    failures++;
}

static void check_reopened_window(void) {
    App a = made_up_app(NULL, 0);
    a.question.is_shown = true;
    a.page = PAGE_SHORTCUTS;
    app_window_shown(&a, false);
    if (!a.question.is_shown && a.page == PAGE_PICTURE) return;
    printf("the window would open again where it was closed, with the old question\n");
    failures++;
}

// In every field with a button beside it, Enter does the same as the button.
static void check_enter_adds(void) {
    static const char *const models[] = {"PG27AQDM"};
    static Drafts drafts;
    App a = made_up_app(models, COUNT(models));
    const size_t before = a.lightbar.rules.program_count;
    a.page = PAGE_LIGHTBAR;
    a.lightbar.rules.trigger = BAR_BY_PROGRAM;
    drafts = DRAFTS_AT_START;
    text_field_set(&drafts.lightbar.process, "blender");
    ui_focus(ui, "lb-rule-proc");
    const DesktopEvent enter = {.kind = EV_KEY_DOWN, .key = {.code = KEY_ENTER}};
    for (int i = 0; i < 6; i++) {
        if (i == 3) ui_event(ui, &enter);
        ui_repaint(ui);
        ui_frame_begin(ui, WIDE, HEIGHT, 1);
        draw_app(ui, &a, &drafts, false);
        ui_frame_end(ui, pixels, WIDE);
    }
    const bool added = a.lightbar.rules.program_count == before + 1;
    lightbar_release(&a.lightbar);
    if (added && !drafts.lightbar.process.text[0]) return;
    printf("Enter adds no rule for the light bar\n");
    failures++;
}

int main(int argc, char **argv) {
    Err err;
    pixels = malloc((size_t)WIDE * HEIGHT * sizeof *pixels);
    ui = ui_new(&err);
    if (!pixels || !ui) {
        printf("cannot start: %s\n", pixels ? err.msg : "out of memory");
        return 1;
    }
    if (argc > 1) folder = argv[1];
    check_kinds_of_monitors();
    check_trouble();
    check_dialogs();
    check_new_version();
    check_nothing_to_show();
    check_reopened_window();
    check_enter_adds();
    ui_free(ui);
    free(pixels);
    arena_release(&arena);
    return failures != 0;
}
