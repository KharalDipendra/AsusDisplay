// Draws every page of the app without a window, with an invented state that has something in every
// list. Two things on one page must not share an id: a click on one would press the other as well.
// Also checks what is left without a monitor and after closing the window.
#include "app/pages/pages.h"
#include "base/arena.h"
#include "base/error.h"
#include "ui/run.h"
#include "ui/ui_state.h" // to look at what can be clicked
#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 1060, HEIGHT = 3000 }; // high enough for the longest page

static int failures;
static Arena arena;
static u32 *pixels;
static Ui *ui;

// ---- the state to draw

static void invent_monitor(AppMonitor *m, const char *id, const char *model) {
    Feature all[MAX_FEATURES];
    *m = (AppMonitor){.id = id,
                      .model = model,
                      .connector = "DP-1",
                      .serial = "S1",
                      .line = product_line(model),
                      .is_oled = is_oled(model),
                      .is_self_calibrating = true,
                      .loaded = true};
    m->feature_count = catalog_build(model, TABLE_NEW, all);
    m->features = NEW_ARRAY(&arena, FeatureState, m->feature_count);
    for (size_t i = 0; i < m->feature_count; i++) {
        m->features[i] = (FeatureState){
            .def = all[i], .current = 1, .max = 100, .supported = true, .offered = {~0ull, ~0ull}};
        if (all[i].choice_count) m->features[i].selected = all[i].choices[0].name;
    }
}

static App *invent_app(void) {
    static AppMonitor monitors[2];
    static Profile profiles[] = {{.name = "Day", .model = "PG27AQDM"},
                                 {.name = "Night", .model = "PG27AQDM"}};
    static ScheduleEntry entries[] = {
        {.id = "1", .name = "Day", .hour = 7, .brightness = 80, .enabled = true},
        {.id = "2", .name = "Night", .hour = 21, .brightness = 20, .enabled = true}};
    static AppRule rules[] = {
        {.id = "1", .name = "mpv", .process = "mpv", .mode = 1, .enabled = true},
        {.id = "2", .name = "cs2", .process = "cs2", .mode = 5, .enabled = true}};
    static InstalledApp apps[] = {{"Player", "mpv"}, {"Game", "cs2"}};
    static LightbarAppRule bar_rules[] = {{"mpv", "Cinema", true}, {"cs2", "Game", true}};
    static LightbarSlot slots[] = {
        {.start_hour = 21, .end_hour = 7, .preset = "Night", .enabled = true},
        {.start_hour = 7, .end_hour = 21, .preset = "Day", .enabled = true}};
    static App a;
    invent_monitor(&monitors[0], "a", "PG27AQDM");
    invent_monitor(&monitors[1], "b", "PA32UCXR");
    a = (App){
        .monitors = monitors,
        .monitor_count = COUNT(monitors),
        .visible_pages = ~0u,
        .settings = settings_defaults(),
        .profiles = {profiles, COUNT(profiles)},
        .schedule = {.enabled = true, .entries = entries, .count = COUNT(entries)},
        .appsync = {.enabled = true,
                    .default_mode = -1,
                    .rules = rules,
                    .rule_count = COUNT(rules)},
        .installed_apps = apps,
        .installed_app_count = COUNT(apps),
        .has_lightbar = true,
        .lightbar_loaded = true,
        .has_dial = true,
        .dial_loaded = true,
        .hotkeys = hotkeys_defaults(),
        .has_taskbar = true,
    };
    a.hotkeys.enabled = true;
    a.lightbar = (LightbarView){.count = 1,
                                .presets = lightbar_default_presets(&arena),
                                .state = {.zones = lightbar_default_zones()}};
    a.lightbar.automation = (LightbarConfig){.mode = BAR_AUTO_SCHEDULE,
                                             .rules = bar_rules,
                                             .slots = slots,
                                             .rule_count = 2,
                                             .slot_count = 2};
    return &a;
}

// ---- drawing and looking

static void draw_until_idle(App *a) {
    for (int i = 0; i < 10 && ui_needs_frame(ui); i++) {
        ui_frame_begin(ui, WIDTH, HEIGHT, 1);
        draw_app(ui, a, false);
        ui_frame_end(ui, pixels, WIDTH);
    }
}

static void check_page(App *a, Page page) {
    a->page = page;
    ui_repaint(ui);
    draw_until_idle(a);
    const Hits *hits = &ui->hits;
    if (hits->count < 20) {
        printf("page %d: hardly anything to click\n", page);
        failures++;
    }
    for (size_t i = 0; i < hits->count; i++) {
        for (size_t k = 0; k < i; k++) {
            if (!hits->at[i].id || hits->at[i].id != hits->at[k].id) continue;
            printf("page %d: the same id at %d,%d and %d,%d\n", page, hits->at[k].at.x,
                   hits->at[k].at.y, hits->at[i].at.x, hits->at[i].at.y);
            failures++;
        }
    }
}

static size_t draw_and_count(App *a) {
    ui_repaint(ui);
    draw_until_idle(a);
    return ui->hits.count;
}

// Without a monitor the sidebar must still offer the Picture page, or nobody finds the way back to
// "Rescan".
static void check_without_monitor(App *a) {
    a->monitor_count = 0;
    a->page = PAGE_SETTINGS;
    a->visible_pages = 1u << PAGE_SETTINGS;
    size_t without = draw_and_count(a);
    a->visible_pages |= 1u << PAGE_PICTURE;
    if (draw_and_count(a) == without + 1) return;
    printf("no monitor: the Picture page cannot be opened\n");
    failures++;
}

static void check_reopened_window(App *a) {
    a->confirm.visible = true;
    a->page = PAGE_HOTKEYS;
    app_window_shown(a, false);
    if (!a->confirm.visible && a->page == PAGE_PICTURE) return;
    printf("the window would open again where it was closed, with the old question\n");
    failures++;
}

int main(void) {
    Err err;
    pixels = malloc((size_t)WIDTH * HEIGHT * sizeof *pixels);
    ui = ui_new(&err);
    if (!pixels || !ui) {
        printf("cannot start: %s\n", pixels ? err.msg : "out of memory");
        return 1;
    }
    App *a = invent_app();
    for (size_t m = 0; m < a->monitor_count; m++) {
        a->active = m;
        for (int page = 0; page < PAGE_COUNT; page++)
            check_page(a, (Page)page);
    }
    check_without_monitor(a);
    check_reopened_window(a);
    ui_free(ui);
    free(pixels);
    arena_release(&arena);
    return failures != 0;
}
