// What should be in effect now: the schedule, the rules for programs and the light bar, and which
// shortcut a key belongs to. The files of all these are in tests/saved.c.
#include "check.h"
#include "saved/lightbar_rules.h"
#include "saved/program_rules.h"
#include "saved/schedule.h"
#include "saved/shortcuts.h"
#include <string.h>

// For a loop over cases: says which one.
#define CHECK_CASE(ok, name) check(__FILE__, __LINE__, ok, name)

enum { MINUTES_OF_DAY = 24 * 60 };

// ---- schedule

static int minutes_since(const ScheduleEntry *e, int now) {
    return (now - (e->hour * 60 + e->minute) + MINUTES_OF_DAY) % MINUTES_OF_DAY;
}

// The entry in effect is the one that started last, counting back over midnight.
static bool is_right_all_day(const Schedule *s) {
    for (int now = 0; now < MINUTES_OF_DAY; now++) {
        int shortest = MINUTES_OF_DAY;
        for (size_t i = 0; i < s->count; i++)
            if (s->at[i].enabled) shortest = MIN(shortest, minutes_since(&s->at[i], now));
        const ScheduleEntry *e = schedule_active(s, now / 60, now % 60);
        bool right = e ? e->enabled && minutes_since(e, now) == shortest
                       : shortest == MINUTES_OF_DAY;
        if (!right) return false;
    }
    return true;
}

static void test_active_entry(void) {
    for (int round = 0; round < 60; round++) {
        ScheduleEntry entries[5];
        Schedule s = {.enabled = true, .at = entries, .count = random_below(6)};
        for (size_t i = 0; i < s.count; i++) {
            entries[i] = (ScheduleEntry){.hour = (u8)random_below(24),
                                         .minute = (u8)(random_below(4) * 15),
                                         .enabled = random_below(4) != 0};
        }
        CHECK(is_right_all_day(&s));
        s.enabled = false;
        CHECK(!schedule_active(&s, 12, 0));
    }
    // Of two at the same time the later one in the list counts, also over midnight.
    ScheduleEntry same[] = {{.hour = 8, .enabled = true}, {.hour = 8, .enabled = true}};
    Schedule s = {.enabled = true, .at = same, .count = COUNT(same)};
    CHECK(schedule_active(&s, 9, 0) == &same[1] && schedule_active(&s, 7, 0) == &same[1]);
}

// ---- light bar

static void test_lightbar_slots(void) {
    enum { NEVER, NIGHT, DAY, SLOTS };
    LightbarSlot slots[SLOTS] = {
        [NEVER] = {.start_hour = 8, .end_hour = 8, .enabled = true},
        [NIGHT] = {.start_hour = 22, .end_hour = 6, .end_minute = 30, .enabled = true},
        [DAY] = {.start_hour = 6, .end_hour = 7, .enabled = true},
    };
    LightbarRules rules = {.trigger = BAR_BY_TIME, .slots = slots, .slot_count = SLOTS};
    bool right = true;
    for (int now = 0; now < MINUTES_OF_DAY; now++) {
        const LightbarSlot *want = NULL;
        if (now < 7 * 60) want = &slots[DAY];
        if (now < 6 * 60 + 30 || now >= 22 * 60) want = &slots[NIGHT];
        right &= lightbar_active_slot(&rules, now / 60, now % 60) == want;
    }
    CHECK(right);
    CHECK(!slot_contains(&slots[NIGHT], MINUTES_OF_DAY) && !slot_contains(&slots[NIGHT], -1));
    slots[NIGHT].enabled = false;
    CHECK(!lightbar_active_slot(&rules, 23, 0) && lightbar_active_slot(&rules, 6, 0));
    rules.trigger = BAR_BY_PROGRAM;
    CHECK(!lightbar_active_slot(&rules, 6, 0));
}

// ---- rules for programs

static void test_program_names(void) {
    static const struct {
        const char *program, *wanted;
        bool matches;
    } CASES[] = {
        {"cs2", "cs2", true},
        {"cs2.exe", "CS2", true},
        {"cs2", " cs2.EXE ", true},
        {"code-insiders", "code", true},
        {"code", "code-insiders", false},
        {"code-insiders.exe", "code.exe", false},
        {"mpv.exe", "v.e", true},
        {"firefox", "", false},
        {"firefox.exe", ".exe", false},
        {"", "x", false},
        {".exe", ".exe", false},
        {"[abc", "{abc", false},
        {"É", "é", false},
    };
    for (size_t i = 0; i < COUNT(CASES); i++)
        CHECK_CASE(program_matches(CASES[i].program, CASES[i].wanted) == CASES[i].matches,
                   CASES[i].program);
}

static const char *process_in_effect(const char *foreground, const char *const *running,
                                     size_t count) {
    static ProgramRule list[] = {{.process = "mpv"},
                                 {.process = "firefox", .enabled = true},
                                 {.process = "cs2", .enabled = true}};
    const ProgramRules rules = {.at = list, .count = COUNT(list)};
    Arena a = {0};
    StrList programs = {.arena = &a};
    for (size_t i = 0; i < count; i++)
        list_push(&programs, running[i]);
    const ProgramRule *rule = program_rules_match(&rules, foreground, &programs);
    arena_release(&a);
    return rule ? rule->process : NULL;
}

static void test_rule_in_effect(void) {
    static const char *const RUNNING[] = {"cs2.exe", "mpv", "firefox"};
    // The order of the rules counts, not that of the programs. The first rule is switched off.
    CHECK_TEXT(process_in_effect(NULL, RUNNING, 3), "firefox");
    CHECK_TEXT(process_in_effect("explorer", RUNNING, 3), "firefox");
    CHECK_TEXT(process_in_effect("cs2", RUNNING, 3), "cs2");
    CHECK_TEXT(process_in_effect("cs2", NULL, 0), "cs2");
    CHECK_TEXT(process_in_effect("mpv", &RUNNING[1], 1), NULL);
    CHECK_TEXT(process_in_effect(NULL, NULL, 0), NULL);
}

// ---- keyboard shortcuts

static void test_default_shortcuts(void) {
    Shortcuts s = shortcuts_defaults();
    bool seen[SHORTCUT_COUNT] = {0};
    for (int i = 0; i < SHORTCUT_COUNT; i++) {
        Shortcut *x = &s.at[i];
        CHECK(!seen[x->id] && x->keys.ctrl && *x->keys.key);
        CHECK(*shortcut_label(x->id) && *shortcut_name(x->id));
        seen[x->id] = x->enabled = true;
        char key[16];
        key_normalize(x->keys.key, key);
        CHECK_TEXT(key, x->keys.key);
    }
    // None is there twice, even with all of them on.
    for (int i = 0; i < SHORTCUT_COUNT; i++)
        CHECK(shortcuts_conflict(&s, s.at[i].id, &s.at[i].keys) == SHORTCUT_COUNT);
}

static void test_conflicts(void) {
    Shortcuts s = shortcuts_defaults();
    Shortcut *menu = &s.at[0];
    CHECK(shortcuts_conflict(&s, SHORTCUT_KVM, &menu->keys) == menu->id);
    menu->enabled = false;
    CHECK(shortcuts_conflict(&s, SHORTCUT_KVM, &menu->keys) == SHORTCUT_COUNT);
    KeyCombo up = {.ctrl = true, .alt = true, .key = "arrowup"}, bare = {.key = "Up"};
    CHECK(shortcuts_conflict(&s, SHORTCUT_KVM, &up) == SHORTCUT_BRIGHTNESS_UP);
    CHECK(shortcuts_conflict(&s, SHORTCUT_KVM, &bare) == SHORTCUT_COUNT);
}

static void test_keys(void) {
    static const char *const KEYS[][2] = {
        {"pageup", "PageUp"}, {"Prior", "PageUp"},   {"PAGEDOWN", "PageDown"},
        {"next", "PageDown"}, {"arrowup", "Up"},     {"ArrowLeft", "Left"},
        {"return", "Enter"},  {"back", "Backspace"}, {"f12", "F12"},
        {" a ", "A"},         {"Mute", "mute"},      {"  ", ""},
    };
    for (size_t i = 0; i < COUNT(KEYS); i++) {
        char key[16];
        key_normalize(KEYS[i][0], key);
        CHECK_TEXT(key, KEYS[i][1]);
    }
    char label[48];
    key_combo_label(&(KeyCombo){.ctrl = true, .alt = true, .key = "PageUp"}, label);
    CHECK_TEXT(label, "Ctrl+Alt+PageUp");
    key_combo_label(&(KeyCombo){.ctrl = true}, label);
    CHECK_TEXT(label, "Unassigned");
}

int main(void) {
    test_active_entry();
    test_lightbar_slots();
    test_program_names();
    test_rule_in_effect();
    test_default_shortcuts();
    test_conflicts();
    test_keys();
    return failures != 0;
}
