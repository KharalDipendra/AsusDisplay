// Profiles, schedule, program rules and keyboard shortcuts. The settings files are compared with
// what version 1.2 wrote.
#include "base/clock.h"
#include "base/config.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include "base/utf16.h"
#include "saved/profiles.h"
#include "saved/program_rules.h"
#include "saved/schedule.h"
#include "saved/shortcuts.h"
#include "system/desktop_entry.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#endif

static int g_failures;
#define CHECK(ok)                                           \
    do {                                                    \
        if (!(ok)) {                                        \
            g_failures++;                                   \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #ok); \
        }                                                   \
    } while (0)
#define CHECK_TEXT(got, want) check_text(__LINE__, got, want)
static void check_text(int line, const char *got, const char *want) {
    if (str_eq(got, want)) return;
    g_failures++;
    printf("%s:%d: got  %s\n  want %s\n", __FILE__, line, got ? got : "(null)",
           want ? want : "(null)");
}

static u32 random_below(u32 n) { // the same numbers in every run
    static u64 state = 1;
    state = state * 6364136223846793005u + 1442695040888963407u;
    return (u32)(state >> 33) % n;
}

// ---- a monitor with a handful of settings

typedef struct {
    bool readable;
    Vcp vcp;
} FakeCode;
static FakeCode g_codes[256];
static const Feature *g_features;
static size_t g_feature_count;
static u8 g_blocked;
static VcpSet g_applied;

bool monitor_get(Monitor *m, u8 code, Vcp *out, Err *err) {
    (void)m;
    if (!g_codes[code].readable) return fail(err, "0x%02X unreadable", code);
    *out = g_codes[code].vcp;
    return true;
}
size_t monitor_features(Monitor *m, bool all, const Feature *out[MAX_FEATURES]) {
    (void)m;
    (void)all;
    for (size_t i = 0; i < g_feature_count; i++)
        out[i] = &g_features[i];
    return g_feature_count;
}
bool monitor_is_blocked(Monitor *m, u8 code) {
    (void)m;
    return code == g_blocked;
}
bool monitor_speaks_asus(Monitor *m) {
    (void)m;
    return false;
}
bool is_locked(const Feature *f, Vcp vcp) {
    return f->kind != KIND_TOGGLE && (vcp.current & f->mask) == (0xFEFE & f->mask);
}
int monitor_apply(Monitor *m, const VcpSet *values, bool skip_unchanged, Err *err) {
    (void)m;
    (void)err;
    CHECK(skip_unchanged);
    g_applied = *values;
    return 7;
}

static void set_code(u8 code, u16 current, u16 max) {
    g_codes[code] = (FakeCode){true, {current, max}};
}

// ---- profiles

static void test_profile_file_names(Arena *a) {
    static const char *const NAMES[][2] = {
        {"Night", "Night"},   {" a/b:c ", "a_b_c"}, {"", "profile"},  {"___", "profile"},
        {"é", "profile"},     {"xéy", "x_y"},       {"con", "_con"},  {"Aux ", "_Aux"},
        {"COM1", "_COM1"},    {"lpt9", "_lpt9"},    {"COM0", "COM0"}, {"COM10", "COM10"},
        {"../../etc", "etc"},
    };
    for (size_t i = 0; i < COUNT(NAMES); i++)
        CHECK_TEXT(profile_file_name(a, NAMES[i][0]), NAMES[i][1]);
}

static const char *parse_and_print(Arena *a, const char *json) {
    Profile p;
    Err err;
    return profile_parse(a, json, "Fallback", &p, &err) ? json_text(a, profile_json(a, &p), false)
                                                        : str_dup(a, err.msg);
}

static void test_profile_parsing(Arena *a) {
    // Our own format. A blank name is replaced, an empty profile refused.
    CHECK_TEXT(
        parse_and_print(
            a, "{\"name\":\"N\",\"model\":\"M\",\"vcp_values\":{\"0x12\":1,\"0x10\":65535}}"),
        "{\"name\":\"N\",\"model\":\"M\",\"vcp_values\":{\"0x10\":65535,\"0x12\":1},\"asus_compat\":{}}");
    CHECK_TEXT(
        parse_and_print(
            a,
            "{\"name\":\" \",\"model\":\"M\",\"vcp_values\":{\"0x10\":1},\"asus_compat\":{\"0x10\":-5}}"),
        "{\"name\":\"Fallback\",\"model\":\"M\",\"vcp_values\":{\"0x10\":1},\"asus_compat\":{\"0x10\":-5}}");
    CHECK_TEXT(parse_and_print(a, "{\"name\":\"N\",\"model\":\"M\",\"vcp_values\":{}}"),
               "no VCP values found in profile JSON");
    // The format of ASUS DisplayWidget Center. Values that do not fit 16 bits are only kept for
    // ASUS.
    CHECK_TEXT(
        parse_and_print(
            a,
            "{\"ModelName\":\"PA32UCXR\",\"ProductLine\":\"ProArt\",\"DisplayMode\":\"s/RGB\","
            "\"vcp\":{\"E3\":\"1535\",\"10\":\"40\",\"E6\":\"0x2\",\"1a\":48,\"16\":70000,\"18\":true}}"),
        "{\"name\":\"s_RGB\",\"model\":\"PA32UCXR\",\"vcp_values\":{\"0x10\":40,\"0x1A\":48,\"0xE3\":1535,\"0xE6\":2},"
        "\"asus_compat\":{\"0x10\":40,\"0x16\":70000,\"0x1A\":48,\"0xE3\":1535,\"0xE6\":2}}");
    // Only the codes, with nothing around them.
    CHECK_TEXT(parse_and_print(a, "{\"0x10\":\"30\",\"12\":5}"),
               "{\"name\":\"Fallback\",\"model\":\"ASUS\",\"vcp_values\":{\"0x10\":30,\"0x12\":5},"
               "\"asus_compat\":{\"0x10\":30,\"0x12\":5}}");
    CHECK_TEXT(parse_and_print(a, "{\"+10\":50,\"-12\":60,\"0x+1\":1,\"100\":1,\"\":1,\"ZZ\":1}"),
               "no VCP values found in profile JSON");
    static const char *const BROKEN[] = {"", "{", "[]", "5", "{\"10\":1}x", "{\"10\":1,}"};
    for (size_t i = 0; i < COUNT(BROKEN); i++)
        CHECK(str_starts(parse_and_print(a, BROKEN[i]), "invalid profile JSON"));
}

static void test_profile_folder(Arena *a) {
    ProfileValue value = {"0x10", 50};
    Profile slash = {.name = "A/B", .model = "X", .values = &value, .value_count = 1},
            other = slash, found;
    const char *dir = profiles_dir(a), *path = profile_save(a, &slash, NULL);
    CHECK_TEXT(path, path_join(a, dir, "A_B.json"));
    CHECK_TEXT(
        read_text(a, path),
        "{\n  \"name\": \"A/B\",\n  \"model\": \"X\",\n  \"vcp_values\": {\n    \"0x10\": 50\n  },\n  \"asus_compat\": {}\n}");
    Err err;
    CHECK(profile_load(a, "a/b", &found, &err) && str_eq(found.name, "A/B")
          && found.values[0].value == 50);
    CHECK(!profile_load(a, "A:B", &found, &err)); // the same file name, but not the same profile
    CHECK_TEXT(err.msg, "profile 'A:B' not found");
    // A profile counts under the name inside the file, whatever the file is called.
    other.name = "Renamed";
    const char *moved = path_join(a, dir, "something else.json");
    CHECK(profile_export(&other, moved, NULL) && profile_load(a, "RENAMED", &found, NULL));
    CHECK(write_text(path_join(a, dir, "broken.json"), "{", NULL)
          && write_text(path_join(a, dir, "notes.txt"), "{}", NULL));
    Profiles all = profiles_list(a);
    CHECK(all.count == 2 && str_eq(all.at[0].name, "A/B") && str_eq(all.at[1].name, "Renamed"));
    CHECK(profile_delete("renamed", NULL) && !path_exists(moved) && path_exists(path));
    CHECK(!profile_delete("renamed", &err));

    CHECK(profile_export_dwc(&slash, LINE_PROART, moved, NULL));
    CHECK_TEXT(read_text(a, moved),
               "{\n  \"ModelName\": \"X\",\n  \"ProductLine\": \"ProArt\",\n"
               "  \"DisplayMode\": \"A/B\",\n  \"vcp\": {\n    \"10\": \"50\"\n  }\n}");
    // Importing takes the name from the file when there is none inside, and keeps a copy with the
    // other profiles.
    const char *plain = path_join(a, config_dir(a), "My profile!.json");
    CHECK(write_text(plain, "{\"10\":\"44\"}", NULL) && profile_import(a, plain, &found, &err)
          && str_eq(found.name, "My profile"));
    CHECK(path_exists(path_join(a, dir, "My profile.json")));
    CHECK(!profile_import(a, path_join(a, dir, "missing.json"), &found, &err));
    CHECK(write_text(plain, str_fmt(a, "{\"10\":\"44\"%300000s}", ""), NULL)
          && !profile_import(a, plain, &found, &err));
    CHECK(str_ends(err.msg, "too large for a profile"));
}

// A profile must bring a monitor back to how it looked, but never lock its buttons, start a
// cleaning cycle or reset it.
static void test_profile_capture(Arena *a) {
    static const Feature FEATURES[] = {
        {.key = "brightness", .kind = KIND_CONTINUOUS, .code = 0x10, .mask = 0xFFFF},
        {.key = "volume", .kind = KIND_CONTINUOUS, .code = 0x62, .mask = 0xFFFF},
        {.key = "blocked", .kind = KIND_ENUM, .code = 0xE8, .mask = 0xFFFF},
        {.key = "power", .kind = KIND_ENUM, .code = 0xD6, .mask = 0xFFFF, .force = true},
        {.key = "reset", .kind = KIND_ACTION, .code = 0xEC, .mask = 0xFFFF},
        {.key = "firmware", .kind = KIND_INFO, .code = 0xFF, .mask = 0xFFFF},
        {.key = "key-lock", .kind = KIND_TOGGLE, .code = 0xFC, .mask = 0xFFFF},
        {.key = "low-half", .kind = KIND_ENUM, .code = 0xFB, .mask = 0x00FF, .packed = true},
        {.key = "high-half", .kind = KIND_ENUM, .code = 0xFB, .mask = 0xFF00, .packed = true},
        {.key = "toggle", .kind = KIND_TOGGLE, .code = 0xFD, .mask = 0x0008, .bit = 0x0008},
        {.key = "unreadable", .kind = KIND_ENUM, .code = 0xF0, .mask = 0xFFFF},
    };
    g_features = FEATURES;
    g_feature_count = COUNT(FEATURES);
    g_blocked = 0xE8;
    static const u8 CODES[] = {0x10, 0x62, 0xE8, 0xD6, 0xEC, 0xFF, 0xFC, 0xFB, 0xDC, 0xE3, 0x12};
    for (size_t i = 0; i < COUNT(CODES); i++)
        set_code(CODES[i], 7, 100);
    set_code(0xFD, 0x7859, 0x7879);
    set_code(0x16, 0xFE, 0xFE); // locked in this mode
    Monitor m = {.model = "PA32UCXR", .line = LINE_PROART, .is_asus = true};
    Profile p;
    CHECK(profile_capture(a, &m, "Mine", &p, NULL));
    CHECK_TEXT(
        json_text(a, profile_json(a, &p), false),
        "{\"name\":\"Mine\",\"model\":\"PA32UCXR\",\"vcp_values\":{\"0x10\":7,\"0x12\":7,\"0x62\":7,\"0xE3\":7,"
        "\"0xFB\":7,\"0xFD\":30793},"
        "\"asus_compat\":{\"0x10\":7,\"0x12\":7,\"0xE3\":7}}");
    set_code(0xFB, 0x03FE, 0x0AFE); // half of it is locked
    m.line = LINE_GAMING;
    CHECK(profile_capture(a, &m, "Mine", &p, NULL));
    CHECK_TEXT(
        json_text(a, profile_json(a, &p), false),
        "{\"name\":\"Mine\",\"model\":\"PA32UCXR\",\"vcp_values\":{\"0x10\":7,\"0x12\":7,\"0x62\":7,\"0xDC\":7,"
        "\"0xFD\":30793},"
        "\"asus_compat\":{\"0x10\":7,\"0x12\":7,\"0xDC\":7}}");
    m.is_asus = false; // the mode code means something else on other brands
    CHECK(profile_capture(a, &m, "Mine", &p, NULL) && p.value_count == 4 && p.asus_count == 2);

    CHECK(profile_apply(&m, &p, NULL) == 7);
    CHECK(set_has(&g_applied, 0xFD) && g_applied.value[0xFD] == 30793
          && !set_has(&g_applied, 0xDC));
    memset(g_codes, 0, sizeof g_codes);
    Err err;
    CHECK(!profile_capture(a, &m, "Mine", &p, &err) && str_ends(err.msg, "unreadable"));
}

// ---- settings files

// Writes `given` as the settings file; the caller loads and saves it, and the result must be
// `want`.
static void put_config(Arena *a, const char *file, const char *text) {
    CHECK(write_text(config_path(a, file), text, NULL));
}
#define CHECK_CONFIG(a, file, want) CHECK_TEXT(read_text(a, config_path(a, file)), want)

static void test_schedule_file(Arena *a) {
    put_config(
        a, "schedule.json",
        "{\"enabled\":true,\"entries\":[{\"id\":\"a\",\"name\":\"Night\",\"hour\":22,\"minute\":30,"
        "\"target_brightness\":20,\"enabled\":true}]}");
    Schedule s = schedule_load(a);
    CHECK(s.enabled && s.count == 1 && s.entries[0].brightness == 20 && !s.entries[0].profile
          && !s.monitor);
    CHECK(schedule_save(&s, NULL));
    CHECK_CONFIG(
        a, "schedule.json",
        "{\n  \"enabled\": true,\n  \"target_monitor\": null,\n  \"entries\": [\n    {\n      \"id\": \"a\",\n"
        "      \"name\": \"Night\",\n"
        "      \"hour\": 22,\n      \"minute\": 30,\n      \"target_brightness\": 20,\n      \"target_profile\": null,\n"
        "      \"enabled\": true\n    }\n  ]\n}");
    // One damaged entry and the whole file is ignored, as before.
    put_config(
        a, "schedule.json",
        "{\"enabled\":true,\"entries\":[{\"id\":\"a\",\"name\":\"N\",\"hour\":300,\"minute\":0,\"enabled\":true}]}");
    s = schedule_load(a);
    CHECK(!s.enabled && !s.count);
}

static void test_appsync_file(Arena *a) {
    put_config(
        a, "appsync.json",
        "{\"enabled\":true,\"poll_interval_ms\":1500,\"default_mode\":null,\"rules\":[{\"id\":\"r\",\"name\":\"Game\","
        "\"process_match\":\"cs2\",\"target_mode\":4,\"target_profile\":null,\"enabled\":true}]}");
    AppSync c = appsync_load(a);
    CHECK(c.enabled && c.poll_ms == 1500 && c.default_mode == -1 && c.rule_count == 1
          && c.rules[0].mode == 4 && !c.rules[0].profile);
    CHECK(appsync_save(&c, NULL));
    CHECK_CONFIG(
        a, "appsync.json",
        "{\n  \"enabled\": true,\n  \"poll_interval_ms\": 1500,\n  \"default_mode\": null,\n  \"target_monitor\": null,\n"
        "  \"only_when_on_monitor\": false,\n  \"rules\": [\n    {\n      \"id\": \"r\",\n      \"name\": \"Game\",\n"
        "      \"process_match\": \"cs2\",\n      \"target_mode\": 4,\n      \"target_profile\": null,\n"
        "      \"monitor\": null,\n"
        "      \"enabled\": true\n    }\n  ]\n}");
    put_config(a, "appsync.json", "{\"enabled\":true}");
    c = appsync_load(a);
    CHECK(!c.enabled && !c.rule_count && c.default_mode == -1);
}

static void test_hotkeys_file(Arena *a) {
    remove_file(config_path(a, "hotkeys.json"));
    CHECK(hotkeys_load(true).enabled && !hotkeys_load(false).enabled);
    // Bindings that are not in the file are added with their defaults, after those that are.
    put_config(a, "hotkeys.json",
               "{\"bindings\":[{\"action\":\"cycle-input\",\"enabled\":true,"
               "\"combo\":{\"ctrl\":true,\"alt\":false,\"shift\":true,\"key\":\"I\"}}]}");
    Hotkeys h = hotkeys_load(true);
    CHECK(!h.enabled && h.target_under_cursor && h.ez_osd_nav && !h.gamepad_osd);
    CHECK(h.bindings[0].action == HK_CYCLE_INPUT && h.bindings[0].combo.shift
          && h.bindings[1].action == HK_EZ_OSD_TOGGLE);
    CHECK(hotkeys_save(&h, NULL));
    CHECK(str_starts(
        read_text(a, config_path(a, "hotkeys.json")),
        "{\n  \"enabled\": false,\n  \"target_under_cursor\": true,\n  \"ez_osd_nav_enabled\": true,\n"
        "  \"gamepad_osd_enabled\": false,\n"
        "  \"bindings\": [\n    {\n      \"action\": \"cycle-input\",\n      \"enabled\": true,\n      \"combo\": {\n"
        "        \"ctrl\": true,\n        \"alt\": false,\n        \"shift\": true,\n        \"key\": \"I\"\n"
        "      }\n    },\n    {\n"
        "      \"action\": \"ez-osd-toggle\","));
    Hotkeys again = hotkeys_load(true);
    bool same = true;
    for (int i = 0; i < HK_COUNT; i++) {
        const HotkeyBinding *x = &h.bindings[i], *y = &again.bindings[i];
        same &= x->action == y->action && str_eq(x->combo.key, y->combo.key);
    }
    CHECK(same);
}

// ---- schedule

static void test_parse_time(void) {
    static const struct {
        const char *text;
        int minutes;
    } TIMES[] = {
        {"00:00", 0}, {"23:59", 1439}, {"7:05", 425}, {"24:00", -1}, {"12:60", -1},
        {"", -1},     {":", -1},       {"12", -1},    {"-1:00", -1}, {"a:b", -1},
    };
    for (size_t i = 0; i < COUNT(TIMES); i++) {
        u8 hour = 0, minute = 0;
        bool ok = parse_time(TIMES[i].text, &hour, &minute);
        CHECK(ok == (TIMES[i].minutes >= 0) && (!ok || hour * 60 + minute == TIMES[i].minutes));
    }
}

// The entry in effect is the one that started last, counting back over midnight. Checked for every
// minute of the day.
static void test_active_entry(void) {
    for (int round = 0; round < 60; round++) {
        ScheduleEntry entries[5];
        size_t count = random_below(6);
        for (size_t i = 0; i < count; i++) {
            entries[i] = (ScheduleEntry){.hour = (u8)random_below(24),
                                         .minute = (u8)(random_below(4) * 15),
                                         .enabled = random_below(4) != 0};
        }
        Schedule s = {.enabled = true, .entries = entries, .count = count};
        for (int now = 0; now < 1440; now++) {
            int best = 1440;
            for (size_t i = 0; i < count; i++) {
                int age = (now - (entries[i].hour * 60 + entries[i].minute) + 1440) % 1440;
                if (entries[i].enabled) best = MIN(best, age);
            }
            const ScheduleEntry *e = schedule_active(&s, now / 60, now % 60);
            bool right = e ? e->enabled && (now - (e->hour * 60 + e->minute) + 1440) % 1440 == best
                           : best == 1440;
            if (!right) {
                CHECK(!"schedule_active picks the entry that started last");
                return;
            }
        }
        s.enabled = false;
        CHECK(!schedule_active(&s, 12, 0));
    }
}

// ---- program rules

// The meaning of a rule, written without any shortcut: same name with or without ".exe", or part of
// the name.
static bool rule_fits(Arena *a, const char *pattern, const char *program) {
    char *rule = str_lower(a, str_trim(a, pattern)), *name = str_lower(a, str_trim(a, program));
    char *rule_stem = str_ends(rule, ".exe") ? str_dupn(a, rule, strlen(rule) - 4) : rule;
    char *stem = str_ends(name, ".exe") ? str_dupn(a, name, strlen(name) - 4) : name;
    return *rule_stem && *stem && (str_eq(stem, rule_stem) || strstr(name, rule));
}

static void test_matching(void) {
    static const char *const NAMES[] = {
        "cs2",     "cs2.exe", " CS2.EXE",    "code", "Code-Insiders.exe",
        "mpv.exe", "mpv",     "firefox.exe", ".exe", "   ",
        "",        "s2.e",    "[abc",        "{abc", "É",
    };
    Arena a = {0};
    for (int round = 0; round < 20000; round++) {
        arena_reset(&a);
        AppRule rules[70]; // more than are compared in one go
        size_t count = random_below(20) ? random_below(8) : COUNT(rules);
        for (size_t i = 0; i < count; i++) {
            rules[i] = (AppRule){.process = NAMES[random_below(COUNT(NAMES))],
                                 .enabled = random_below(count > 8 ? 40 : 4) == 0};
        }
        StrList running = {.arena = &a};
        for (u32 n = random_below(6); n; n--)
            list_push(&running, NAMES[random_below(COUNT(NAMES))]);
        const char *foreground = random_below(3) ? NAMES[random_below(COUNT(NAMES))] : NULL;

        const AppRule *in_front = NULL, *anywhere = NULL;
        for (size_t i = count; i-- > 0;) {
            if (!rules[i].enabled) continue;
            if (foreground && rule_fits(&a, rules[i].process, foreground)) in_front = &rules[i];
            for (size_t p = 0; p < running.len; p++)
                if (rule_fits(&a, rules[i].process, running.at[p])) anywhere = &rules[i];
        }
        AppSync c = {.rules = rules, .rule_count = count};
        const AppRule *hit = appsync_match(&c, foreground, &running);
        if (hit != (in_front ? in_front : anywhere)) {
            CHECK(!"appsync_match agrees with the plain definition");
            break;
        }
    }
    arena_release(&a);
}

static void test_program_names(Arena *a) {
    static const char *const NAMES[][2] = {
        {"/usr/bin/Cyberpunk2077", "cyberpunk2077"},
        {"Z:\\games\\Cyberpunk 2077\\bin\\Cyberpunk2077.exe", "cyberpunk2077.exe"},
        {"   ", NULL},
        {"///", NULL},
        {" mpv ", "mpv"},
    };
    for (size_t i = 0; i < COUNT(NAMES); i++)
        CHECK_TEXT(exe_basename(a, NAMES[i][0]), NAMES[i][1]);

    static const struct {
        const char *text, *name, *process;
    } ENTRIES[] = {
        {"[Desktop Entry]\nName=Blender\nExec=\"/usr/bin/blender\" %f\n", "Blender", "blender"},
        {"[Desktop Entry]\r\nName=Game\r\nExec=env A=1 B=2 \"/opt/my games/run\" %U\r\n", "Game",
         "run"},
        {"[Desktop Entry]\nName=Hidden\nNoDisplay=true\nExec=/bin/foo\n", NULL, NULL},
        {"[Desktop Entry]\nName=Nothing to run\n", NULL, NULL},
        {"[Desktop Entry]\nExec=nameless\n", NULL, NULL},
    };
    for (size_t i = 0; i < COUNT(ENTRIES); i++) {
        InstalledApp app = {0};
        CHECK(desktop_entry_parse(a, ENTRIES[i].text, &app) == (ENTRIES[i].name != NULL));
        if (ENTRIES[i].name) {
            CHECK_TEXT(app.name, ENTRIES[i].name);
            CHECK_TEXT(app.process, ENTRIES[i].process);
        }
    }
}

// Whatever is running, this test is.
static void test_running_programs(Arena *a) {
    const char *self = exe_basename(a, exe_path(a));
    StrList running = running_apps(a).processes;
    CHECK(list_has(&running, self));
    size_t count;
    InstalledApp *apps = installed_apps(a, &count);
    for (size_t i = 1; i < count; i++)
        CHECK(str_cmpi(apps[i - 1].name, apps[i].name) <= 0);
}

// ---- keyboard shortcuts

static void test_hotkeys(void) {
    Hotkeys h = hotkeys_defaults();
    char text[48];
    bool seen[HK_COUNT] = {0};
    for (int i = 0; i < HK_COUNT; i++) {
        HotkeyBinding *b = &h.bindings[i];
        CHECK(!seen[b->action] && combo_valid(&b->combo) && *hotkey_label(b->action)
              && *hotkey_id(b->action));
        seen[b->action] = b->enabled = true;
        key_normalize(b->combo.key, text);
        CHECK_TEXT(text, b->combo.key);
    }
    for (int i = 0; i < HK_COUNT; i++)
        CHECK(hotkeys_conflict(&h, h.bindings[i].action, &h.bindings[i].combo) == -1);
    CHECK(hotkeys_conflict(&h, HK_TOGGLE_KVM, &h.bindings[0].combo) == (int)h.bindings[0].action);
    h.bindings[0].enabled = false;
    CHECK(hotkeys_conflict(&h, HK_TOGGLE_KVM, &h.bindings[0].combo) == -1);

    static const char *const KEYS[][2] = {
        {"pageup", "PageUp"}, {"Prior", "PageUp"},   {"PAGEDOWN", "PageDown"},
        {"next", "PageDown"}, {"arrowup", "Up"},     {"ArrowLeft", "Left"},
        {"return", "Enter"},  {"back", "Backspace"}, {"f12", "F12"},
        {"a", "A"},
    };
    for (size_t i = 0; i < COUNT(KEYS); i++) {
        key_normalize(KEYS[i][0], text);
        CHECK_TEXT(text, KEYS[i][1]);
    }
    combo_label(&(KeyCombo){.ctrl = true, .alt = true, .key = "PageUp"}, text);
    CHECK_TEXT(text, "Ctrl+Alt+PageUp");
    CHECK(!combo_valid(&(KeyCombo){.ctrl = true}));
}

// ---- main

static void use_settings_folder(const char *folder) {
#ifdef _WIN32
    Arena t = {0};
    SetEnvironmentVariableW(L"APPDATA", utf16(&t, folder));
    arena_release(&t);
#else
    setenv("XDG_CONFIG_HOME", folder, 1);
#endif
}

static void remove_folder(Arena *a, const char *folder) {
    StrList files = list_dir(a, folder);
    for (size_t i = 0; i < files.len; i++) {
        const char *path = path_join(a, folder, files.at[i]);
        if (path_is_dir(path))
            remove_folder(a, path);
        else
            remove_file(path);
    }
    rmdir(folder);
}

int main(void) {
    Arena a = {0};
    const char *folder = str_fmt(&a, "%s/asusdisplay-test-automation-%llu", temp_dir(&a),
                                 (unsigned long long)now_us());
    use_settings_folder(folder);
    test_profile_file_names(&a);
    test_profile_parsing(&a);
    test_profile_folder(&a);
    test_profile_capture(&a);
    test_schedule_file(&a);
    test_appsync_file(&a);
    test_hotkeys_file(&a);
    test_parse_time();
    test_active_entry();
    test_matching();
    test_program_names(&a);
    test_running_programs(&a);
    test_hotkeys();
    remove_folder(&a, folder);
    arena_release(&a);
    return g_failures != 0;
}
