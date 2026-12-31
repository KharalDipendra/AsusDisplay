// The settings files: what they may leave out, what makes them damaged, and that they are written
// as version 1.2 wrote them. Profiles are in tests/profiles.c.
#include "check.h"
#include "base/config.h"
#include "saved/battery_options.h"
#include "saved/lightbar_presets.h"
#include "saved/lightbar_rules.h"
#include "saved/preferences.h"
#include "saved/program_rules.h"
#include "saved/schedule.h"
#include "saved/shortcuts.h"

static void put_file(Arena *a, const char *file, const char *text) {
    CHECK(write_text(config_path(a, file), text, NULL));
}
#define CHECK_FILE(a, file, want) CHECK_TEXT(read_text(a, config_path(a, file)), want)

// ---- settings.json

static const char SETTINGS[] = "settings.json";

static const char DEFAULT_SETTINGS[] = "{\n"
                                       "  \"sync_brightness\": false,\n"
                                       "  \"mode_sync\": false,\n"
                                       "  \"auto_rotate\": false,\n"
                                       "  \"sleep_multiplier\": 1.0,\n"
                                       "  \"hotkeys_enabled\": false,\n"
                                       "  \"idle_dim_minutes\": 0,\n"
                                       "  \"idle_dim_level\": 5,\n"
                                       "  \"target_mode\": false,\n"
                                       "  \"theme\": \"rose-pine\",\n"
                                       "  \"text_rendering\": \"grayscale\",\n"
                                       "  \"ui_language\": \"en\",\n"
                                       "  \"sync_osd_language\": false,\n"
                                       "  \"appsync_poll_ms\": 2000,\n"
                                       "  \"auto_check_updates\": true\n"
                                       "}";

// The file after loading `text` and saving what came of it.
static const char *settings_after(Arena *a, const char *text) {
    put_file(a, SETTINGS, text);
    Preferences p = preferences_load();
    CHECK(preferences_save(&p, NULL));
    return read_text(a, config_path(a, SETTINGS));
}

static void test_preferences(Arena *a) {
    remove_file(config_path(a, SETTINGS));
    Preferences p = preferences_load();
    CHECK(preferences_save(&p, NULL));
    CHECK_FILE(a, SETTINGS, DEFAULT_SETTINGS);
    CHECK_TEXT(settings_after(a, "{\"auto_sync_hdr\":true}"), DEFAULT_SETTINGS);

    static const char EVERYTHING[] = "{\n"
                                     "  \"sync_brightness\": true,\n"
                                     "  \"mode_sync\": true,\n"
                                     "  \"auto_rotate\": true,\n"
                                     "  \"sleep_multiplier\": 2.5,\n"
                                     "  \"hotkeys_enabled\": true,\n"
                                     "  \"idle_dim_minutes\": 10,\n"
                                     "  \"idle_dim_level\": 20,\n"
                                     "  \"target_mode\": true,\n"
                                     "  \"theme\": \"auto\",\n"
                                     "  \"text_rendering\": \"subpixel\",\n"
                                     "  \"ui_language\": \"zh-tw\",\n"
                                     "  \"sync_osd_language\": true,\n"
                                     "  \"appsync_poll_ms\": 1500,\n"
                                     "  \"auto_check_updates\": false\n"
                                     "}";
    CHECK_TEXT(settings_after(a, EVERYTHING), EVERYTHING);
}

static void test_preferences_out_of_range(Arena *a) {
    put_file(a, SETTINGS,
             "{\"idle_dim_level\":65535,\"appsync_poll_ms\":0,\"sleep_multiplier\":-5,"
             "\"theme\":\"dawn\",\"ui_language\":\"pt\"}");
    Preferences p = preferences_load();
    CHECK(p.idle_dim_level == 100 && p.program_poll_ms == PROGRAM_POLL_MIN_MS
          && p.sleep_multiplier == 1.0);
    CHECK(p.theme == THEME_ROSE_PINE_LIGHT && p.language == LANGUAGE_PT);
    put_file(a, SETTINGS, "{\"appsync_poll_ms\":9223372036854775807}");
    CHECK(preferences_load().program_poll_ms == PROGRAM_POLL_MAX_MS);
}

static void test_damaged_preferences(Arena *a) {
    static const char *const DAMAGED[] = {
        "",
        "{",
        "[]",
        "{\"mode_sync\":true,\"auto_rotate\":1}",
        "{\"mode_sync\":true,\"auto_rotate\":null}",
        "{\"mode_sync\":true,\"idle_dim_minutes\":65536}",
        "{\"mode_sync\":true,\"idle_dim_level\":-1}",
        "{\"mode_sync\":true,\"sleep_multiplier\":\"1\"}",
        "{\"mode_sync\":true,\"appsync_poll_ms\":1.5}",
        "{\"mode_sync\":true,\"theme\":\"pink\"}",
        "{\"mode_sync\":true,\"text_rendering\":7}",
        "{\"mode_sync\":true,\"ui_language\":\"tlh\"}",
    };
    for (size_t i = 0; i < COUNT(DAMAGED); i++)
        CHECK_TEXT(settings_after(a, DAMAGED[i]), DEFAULT_SETTINGS);
}

// The words for themes, ways to draw text and languages.
static void test_ids(void) {
    Theme theme;
    for (int i = 0; i < THEME_COUNT; i++) {
        CHECK(theme_from_id(theme_id((Theme)i), &theme) && theme == (Theme)i);
        CHECK(*theme_label((Theme)i));
    }
    CHECK(theme_from_id("pro-art", &theme) && theme == THEME_PROART);
    CHECK(theme_from_id("rose-pine-dawn", &theme) && theme == THEME_ROSE_PINE_LIGHT);
    CHECK(!theme_from_id("nonsense", &theme) && theme == THEME_ROSE_PINE_LIGHT);

    TextRendering rendering;
    for (int i = 0; i < TEXT_RENDERING_COUNT; i++) {
        const char *id = text_rendering_id((TextRendering)i);
        CHECK(text_rendering_from_id(id, &rendering) && rendering == (TextRendering)i);
        CHECK(*text_rendering_label((TextRendering)i));
    }

    Language language;
    for (int i = 0; i < LANGUAGE_COUNT; i++) {
        CHECK(language_from_id(language_id((Language)i), &language) && language == (Language)i);
        CHECK(*language_label((Language)i));
    }
    CHECK(!language_from_id("pt-br", &language) && !language_from_id(NULL, &language));
}

// ---- schedule.json

static const char SCHEDULE[] = "schedule.json";

static void test_schedule(Arena *a) {
    put_file(a, SCHEDULE,
             "{\"enabled\":true,\"entries\":[{\"id\":\"a\",\"name\":\"Night\",\"hour\":22,"
             "\"minute\":30,\"target_brightness\":20,\"enabled\":true}]}");
    Schedule s = schedule_load(a);
    CHECK(s.enabled && s.count == 1 && s.at[0].brightness == 20 && !s.at[0].profile && !s.monitor);
    s = schedule_copy(a, &s);
    CHECK(schedule_save(&s, NULL));
    CHECK_FILE(a, SCHEDULE,
               "{\n  \"enabled\": true,\n  \"target_monitor\": null,\n  \"entries\": [\n    {\n"
               "      \"id\": \"a\",\n      \"name\": \"Night\",\n      \"hour\": 22,\n"
               "      \"minute\": 30,\n      \"target_brightness\": 20,\n"
               "      \"target_profile\": null,\n      \"enabled\": true\n    }\n  ]\n}");
}

static void test_damaged_schedule(Arena *a) {
    // One damaged entry and the whole file is ignored.
    static const char *const DAMAGED[] = {
        "{\"enabled\":true}",
        "{\"enabled\":true,\"entries\":{}}",
        "{\"enabled\":true,\"entries\":[{\"id\":\"a\",\"name\":\"N\",\"hour\":1,\"minute\":0,"
        "\"enabled\":true},{}]}",
        "{\"enabled\":true,\"entries\":[{\"id\":\"a\",\"name\":\"N\",\"hour\":300,\"minute\":0,"
        "\"enabled\":true}]}",
    };
    for (size_t i = 0; i < COUNT(DAMAGED); i++) {
        put_file(a, SCHEDULE, DAMAGED[i]);
        Schedule s = schedule_load(a);
        CHECK(!s.enabled && !s.count);
    }
}

// ---- appsync.json

static const char PROGRAM_RULES[] = "appsync.json";

static void test_program_rules(Arena *a) {
    put_file(a, PROGRAM_RULES,
             "{\"enabled\":true,\"poll_interval_ms\":1500,\"default_mode\":null,\"rules\":[{"
             "\"id\":\"r\",\"name\":\"Game\",\"process_match\":\"cs2\",\"target_mode\":4,"
             "\"target_profile\":null,\"enabled\":true}]}");
    ProgramRules r = program_rules_load(a);
    CHECK(r.enabled && r.poll_ms == 1500 && r.default_mode == KEEP_MODE && r.count == 1);
    CHECK(r.at[0].mode == 4 && !r.at[0].profile && !r.at[0].monitor);
    r = program_rules_copy(a, &r);
    CHECK(program_rules_save(&r, NULL));
    CHECK_FILE(a, PROGRAM_RULES,
               "{\n  \"enabled\": true,\n  \"poll_interval_ms\": 1500,\n"
               "  \"default_mode\": null,\n  \"target_monitor\": null,\n"
               "  \"only_when_on_monitor\": false,\n  \"rules\": [\n    {\n"
               "      \"id\": \"r\",\n      \"name\": \"Game\",\n"
               "      \"process_match\": \"cs2\",\n      \"target_mode\": 4,\n"
               "      \"target_profile\": null,\n      \"monitor\": null,\n"
               "      \"enabled\": true\n    }\n  ]\n}");
}

static void test_damaged_program_rules(Arena *a) {
    static const char *const DAMAGED[] = {
        "{\"enabled\":true}",
        "{\"enabled\":true,\"poll_interval_ms\":-1,\"rules\":[]}",
        "{\"enabled\":true,\"poll_interval_ms\":1,\"default_mode\":65536,\"rules\":[]}",
        "{\"enabled\":true,\"poll_interval_ms\":1,\"rules\":[{\"id\":\"r\"}]}",
    };
    for (size_t i = 0; i < COUNT(DAMAGED); i++) {
        put_file(a, PROGRAM_RULES, DAMAGED[i]);
        ProgramRules r = program_rules_load(a);
        CHECK(!r.enabled && !r.count && r.default_mode == KEEP_MODE && r.poll_ms == 2000);
    }
}

// ---- hotkeys.json

static const char SHORTCUTS[] = "hotkeys.json";

static void test_shortcuts(Arena *a) {
    remove_file(config_path(a, SHORTCUTS));
    CHECK(shortcuts_load(true).enabled && !shortcuts_load(false).enabled);
    // Shortcuts that are not in the file follow those that are, with their defaults. Of two for the
    // same action the first one counts.
    put_file(a, SHORTCUTS,
             "{\"bindings\":[{\"action\":\"cycle-input\",\"enabled\":true,"
             "\"combo\":{\"ctrl\":true,\"alt\":false,\"shift\":true,\"key\":\"i\"}},"
             "{\"action\":\"cycle-input\",\"enabled\":false,"
             "\"combo\":{\"ctrl\":true,\"alt\":true,\"shift\":true,\"key\":\"J\"}}]}");
    Shortcuts s = shortcuts_load(true);
    CHECK(!s.enabled && s.under_mouse && s.menu_keys && !s.menu_gamepad);
    CHECK(s.at[0].id == SHORTCUT_NEXT_INPUT && s.at[0].enabled && s.at[0].keys.shift);
    CHECK(s.at[1].id == SHORTCUT_MENU_REMOTE);
    CHECK(shortcuts_save(&s, NULL));
    CHECK(str_starts(read_text(a, config_path(a, SHORTCUTS)),
                     "{\n  \"enabled\": false,\n  \"target_under_cursor\": true,\n"
                     "  \"ez_osd_nav_enabled\": true,\n  \"gamepad_osd_enabled\": false,\n"
                     "  \"bindings\": [\n    {\n      \"action\": \"cycle-input\",\n"
                     "      \"enabled\": true,\n      \"combo\": {\n        \"ctrl\": true,\n"
                     "        \"alt\": false,\n        \"shift\": true,\n"
                     "        \"key\": \"I\"\n      }\n    },\n    {\n"
                     "      \"action\": \"ez-osd-toggle\","));
    Shortcuts again = shortcuts_load(true);
    for (int i = 0; i < SHORTCUT_COUNT; i++) {
        CHECK(again.at[i].id == s.at[i].id);
        CHECK_TEXT(again.at[i].keys.key, s.at[i].keys.key);
    }
}

static void test_damaged_shortcuts(Arena *a) {
    static const char *const DAMAGED[] = {
        "{\"enabled\":1}",
        "{\"bindings\":[{\"action\":\"dance\",\"enabled\":true,"
        "\"combo\":{\"ctrl\":true,\"alt\":false,\"shift\":true,\"key\":\"I\"}}]}",
        "{\"bindings\":[{\"action\":\"cycle-input\",\"enabled\":true,\"combo\":{\"ctrl\":true}}]}",
    };
    for (size_t i = 0; i < COUNT(DAMAGED); i++) {
        put_file(a, SHORTCUTS, DAMAGED[i]);
        CHECK(shortcuts_load(true).enabled && !shortcuts_load(false).enabled);
        CHECK(shortcuts_load(true).at[0].id == SHORTCUT_MENU_REMOTE);
    }
}

// ---- the light bar

static const char PRESETS[] = "lightbar_presets.json", BAR_RULES[] = "lightbar_auto.json";

static void test_lightbar_presets(Arena *a) {
    LightbarPresets p = lightbar_presets_load(a, "S1");
    CHECK(p.count == 7 && str_eq(p.at[0].name, "Reading"));
    p = lightbar_presets_copy(a, &p);
    p.count = 1;
    CHECK(lightbar_presets_save("S1", &p, NULL) && lightbar_presets_save(NULL, &p, NULL));
    CHECK(lightbar_presets_load(a, "S1").count == 1 && lightbar_presets_load(a, " ").count == 1);
    CHECK(lightbar_presets_load(a, "S2").count == 7);
    static const char READING[] =
        "[\n    {\n      \"name\": \"Reading\",\n      \"front_on\": true,\n"
        "      \"brightness\": 80,\n      \"kelvin\": 4500,\n      \"rgb_on\": false,\n"
        "      \"effect\": \"Static\",\n      \"r\": 0,\n      \"g\": 0,\n      \"b\": 0\n    }\n  ]";
    CHECK_FILE(a, PRESETS, str_fmt(a, "{\n  \"S1\": %s,\n  \"default\": %s\n}", READING, READING));
    // A damaged list counts for nothing, and stays as it is when another one is saved.
    put_file(a, PRESETS, str_fmt(a, "{\"S1\":[{\"name\":\"x\"}],\"S2\":%s}", READING));
    CHECK(lightbar_presets_load(a, "S1").count == 7 && lightbar_presets_load(a, "S2").count == 1);
    CHECK(lightbar_presets_save("S3", &p, NULL));
    CHECK_FILE(a, PRESETS,
               str_fmt(a,
                       "{\n  \"S1\": [\n    {\n      \"name\": \"x\"\n    }\n  ],\n"
                       "  \"S2\": %s,\n  \"S3\": %s\n}",
                       READING, READING));
}

static void test_lightbar_rules(Arena *a) {
    put_file(a, BAR_RULES,
             "{\"mode\":\"schedule\",\"auto_off\":\"follow-suspend\",\"schedule_slots\":[{"
             "\"start_hour\":22,\"start_min\":0,\"end_hour\":6,\"end_min\":30,"
             "\"preset_name\":\"Night\",\"enabled\":true}],\"app_rules\":[{"
             "\"process_match\":\"cs2\",\"preset_name\":\"Gaming\",\"enabled\":false}]}");
    LightbarRules rules = lightbar_rules_load(a);
    CHECK(rules.trigger == BAR_BY_TIME && rules.off == BAR_OFF_WITH_SUSPEND && rules.slot_count == 1
          && rules.program_count == 1);
    rules = lightbar_rules_copy(a, &rules);
    CHECK(lightbar_rules_save(&rules, NULL));
    CHECK_FILE(a, BAR_RULES,
               "{\n  \"mode\": \"schedule\",\n  \"auto_off\": \"follow-suspend\",\n"
               "  \"app_rules\": [\n    {\n      \"process_match\": \"cs2\",\n"
               "      \"preset_name\": \"Gaming\",\n      \"enabled\": false\n    }\n  ],\n"
               "  \"schedule_slots\": [\n    {\n      \"start_hour\": 22,\n"
               "      \"start_min\": 0,\n      \"end_hour\": 6,\n      \"end_min\": 30,\n"
               "      \"preset_name\": \"Night\",\n      \"enabled\": true\n    }\n  ]\n}");

    static const char *const DAMAGED[] = {
        "{\"mode\":\"schedule\"}",
        "{\"mode\":\"sometimes\",\"auto_off\":\"none\"}",
        "{\"mode\":\"schedule\",\"auto_off\":\"none\",\"app_rules\":[{}]}",
    };
    for (size_t i = 0; i < COUNT(DAMAGED); i++) {
        put_file(a, BAR_RULES, DAMAGED[i]);
        rules = lightbar_rules_load(a);
        CHECK(rules.trigger == BAR_BY_HAND && rules.off == BAR_STAYS_ON && !rules.program_count);
    }
}

// ---- zenscreen.json

static const char BATTERY[] = "zenscreen.json";

static void test_battery_options(Arena *a) {
    static const char LOW_ONLY[] =
        "{\n  \"battery_mode\": true,\n  \"battery_threshold\": 20,\n"
        "  \"optimized_charging\": false,\n  \"balanced_laptop_battery\": false,\n"
        "  \"stop_pd_out\": false,\n  \"stop_pd_out_threshold\": 20,\n"
        "  \"auto_dim\": false,\n  \"reduce_refresh_on_battery\": false\n}";
    static const char EVERYTHING[] =
        "{\n  \"battery_mode\": true,\n  \"battery_threshold\": 35,\n"
        "  \"optimized_charging\": true,\n  \"balanced_laptop_battery\": true,\n"
        "  \"stop_pd_out\": true,\n  \"stop_pd_out_threshold\": 15,\n"
        "  \"auto_dim\": true,\n  \"reduce_refresh_on_battery\": true\n}";
    put_file(a, BATTERY, "{\"battery_mode\":true}");
    BatteryOptions o = battery_options_load();
    CHECK(o.dim_when_low && o.dim_threshold == 20 && o.power_out_threshold == 20);
    CHECK(battery_options_save(&o, NULL));
    CHECK_FILE(a, BATTERY, LOW_ONLY);

    put_file(a, BATTERY, EVERYTHING);
    o = battery_options_load();
    CHECK(o.pause_when_full && o.spare_laptop && o.stop_power_out && o.power_out_threshold == 15);
    CHECK(battery_options_save(&o, NULL));
    CHECK_FILE(a, BATTERY, EVERYTHING);

    put_file(a, BATTERY, "{\"battery_mode\":true,\"battery_threshold\":256}");
    o = battery_options_load();
    CHECK(!o.dim_when_low && o.dim_threshold == 20);
}

int main(void) {
    Arena a = {0};
    const char *home = use_private_home(&a);
    test_preferences(&a);
    test_preferences_out_of_range(&a);
    test_damaged_preferences(&a);
    test_ids();
    test_schedule(&a);
    test_damaged_schedule(&a);
    test_program_rules(&a);
    test_damaged_program_rules(&a);
    test_shortcuts(&a);
    test_damaged_shortcuts(&a);
    test_lightbar_presets(&a);
    test_lightbar_rules(&a);
    test_battery_options(&a);
    remove_folder(&a, home);
    arena_release(&a);
    return failures != 0;
}
