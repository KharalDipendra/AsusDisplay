// The light bar and the dial while the app runs: requests, rules, and what happens when one is
// unplugged.
#include "base/config.h"
#include "desk_stand_in.h"
#include "gadgets/lightbar.h"
#include "service/gadget_care.h"
#include <string.h>

// ---- USB

static struct {
    size_t lightbars;
    // This many of the next writes go wrong.
    int failures;
    bool has_dial, is_dial_broken;
    u8 dial_mode;
    // What the dial sends next. The first byte counts the reports.
    u8 input[4][5];
    size_t input_count;
    int open;
} usb;

size_t hid_find(const HidFilter *f, Hid *out, size_t max) {
    size_t count = f->pid == LIGHTBAR_PID ? usb.lightbars : usb.has_dial;
    count = MIN(count, max);
    for (size_t i = 0; i < count; i++) {
        out[i] = (Hid){0};
        copy_text(out[i].path, sizeof out[i].path, f->pid == LIGHTBAR_PID ? "bar" : "dial");
        usb.open++;
    }
    return count;
}
void hid_close(Hid *h) {
    CHECK(*h->path);
    *h->path = 0;
    usb.open--;
}
static bool goes_wrong(Err *err) {
    if (usb.failures <= 0) return false;
    usb.failures--;
    fail(err, "broken pipe");
    return true;
}
bool hid_write(Hid *h, const u8 *report, size_t len, Err *err) {
    CHECK(str_eq(h->path, "bar") && len == LIGHTBAR_REPORT_LEN);
    if (goes_wrong(err)) return false;
    u8 brightness;
    u16 kelvin;
    if (!report[2])
        note("glow %u %u,%u,%u", report[5], report[9], report[10], report[11]);
    else if (duty_to_white(report[9], report[10], &brightness, &kelvin))
        note("front %u%% %uK", brightness, (kelvin + 50) / 100 * 100);
    else
        note("front off");
    return true;
}
bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h, (void)report, (void)len;
    return fail(err, "it tells nothing");
}
bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err) {
    enum { SET = 0xC0, MODE = 3 };
    CHECK(str_eq(h->path, "dial") && len == 32);
    if (!usb.has_dial) return fail(err, "it is gone");
    if (report[1] != SET) return true;
    if (goes_wrong(err)) return false;
    if (report[2] == MODE) usb.dial_mode = report[3];
    note("write dial %u %u", report[2], report[3]);
    return true;
}
bool hid_get_feature(Hid *h, u8 *report, size_t len, Err *err) {
    (void)h, (void)len;
    if (usb.is_dial_broken) return fail(err, "it says nothing");
    report[3] = usb.dial_mode;
    return true;
}
void hid_flush(Hid *h) {
    (void)h;
}
int hid_read(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err) {
    CHECK(str_eq(h->path, "dial") && !timeout_ms && len >= 5);
    if (!usb.has_dial) {
        fail(err, "it is gone");
        return -1;
    }
    if (!usb.input_count) return 0;
    memcpy(buf, usb.input[--usb.input_count], 5);
    return 5;
}

// ---- the desk

static GadgetCare care;
static ShortcutActions menu = {.menu_is_open_on = NO_MONITOR};
static Arena arena;
#define EXPECT(want) CHECK_TEXT(take_notes(&arena), want)

static void begin(size_t lightbars, bool has_dial) {
    memset(&usb, 0, sizeof usb);
    usb.lightbars = lightbars;
    usb.has_dial = has_dial;
    usb.dial_mode = DIAL_ASUS;
    open_desk();
    add_monitor("a", "PA32UCDM", "(model(PA32UCDM)vcp(0F 10 D6(01 04 05) EB EF))",
                "F=0x0100/0x0101 10=50/100 D6=1/5 EB=0/1 EF=177/535");
    gadgets_open(&care, &desk);
    EXPECT("light bar rules 0; ");
}
static void end(void) {
    gadgets_close(&care);
    CHECK(!usb.open);
    clear_desk();
}
static void request(Request r) {
    CHECK(gadgets_request(&care, &r));
}

// ---- finding them

static void test_search(void) {
    begin(0, false);
    CHECK(gadgets_need_search(&care) && !gadgets_need_lightbar_rules(&care));
    gadgets_search(&care);
    EXPECT("light bar gone; dial gone; "); // the app waits for that
    gadgets_search(&care);
    EXPECT("");
    usb.lightbars = 1;
    gadgets_search(&care);
    EXPECT("light bar none; ");
    usb.has_dial = true;
    gadgets_search(&care);
    EXPECT("dial AsusRadial; ");
    CHECK(!gadgets_need_search(&care));
    request((Request){.kind = REQUEST_FIND_LIGHTBAR});
    request((Request){.kind = REQUEST_FIND_DIAL});
    EXPECT("light bar none; dial AsusRadial; ");
    CHECK(!gadgets_request(&care, &(Request){.kind = REQUEST_READ}));
    end();

    begin(0, true); // a dial that does not answer
    usb.is_dial_broken = true;
    gadgets_search(&care);
    EXPECT("light bar gone; dial gone; ");
    CHECK(!usb.open);
    end();
}

// The longer nothing is found, the rarer the search.
static void test_pause_between_searches(void) {
    begin(0, false);
    u32 shortest = care.search_pause_ms;
    gadgets_search(&care);
    CHECK(care.search_pause_ms == shortest); // the one that the app waits for
    gadgets_search(&care);
    CHECK(care.search_pause_ms == 2 * shortest);
    for (int i = 0; i < 40; i++)
        gadgets_search(&care);
    CHECK(care.search_pause_ms > shortest && care.search_pause_ms <= 60000);
    usb.has_dial = true;
    gadgets_search(&care);
    CHECK(care.has_dial && care.search_pause_ms == shortest);
    gadgets_search(&care);
    gadgets_search(&care);
    usb.has_dial = false; // whoever unplugs it plugs it in again soon
    gadgets_read_dial(&care, &menu);
    CHECK(!care.has_dial && care.search_pause_ms == shortest);
    gadgets_search(&care);
    request((Request){.kind = REQUEST_FIND_LIGHTBAR});
    CHECK(care.search_pause_ms == shortest);
    end();
}

// ---- the light bar

static void test_lightbar_requests(void) {
    begin(2, false);
    gadgets_search(&care);
    take_notes(&arena);
    request((Request){.kind = REQUEST_LIGHTBAR_POWER, .lightbar_power.on = true});
    EXPECT("front 70% 4600K; glow 1 0,0,0; front 70% 4600K; glow 1 0,0,0; light bar none; ");
    usb.lightbars = 1;
    request((Request){.kind = REQUEST_FIND_LIGHTBAR});
    take_notes(&arena);
    request((Request){.kind = REQUEST_LIGHTBAR_FRONT,
                      .lightbar_front = {.on = true, .brightness = 200, .kelvin = 9000}});
    EXPECT("front 100% 6500K; light bar none; ");
    request((Request){.kind = REQUEST_LIGHTBAR_BRIGHTNESS, .lightbar_brightness.percent = 40});
    EXPECT("front 40% 6500K; light bar none; ");
    request((Request){.kind = REQUEST_LIGHTBAR_BRIGHTNESS});
    EXPECT("front off; light bar none; ");
    request((Request){.kind = REQUEST_LIGHTBAR_GLOW,
                      .lightbar_glow = {.on = true, .glow = GLOW_CYCLE, .r = 1, .g = 2, .b = 3}});
    EXPECT("glow 4 1,2,3; light bar none; ");
    request((Request){.kind = REQUEST_LIGHTBAR_POWER, .lightbar_power.on = false});
    EXPECT("front off; glow 1 0,0,0; light bar none; ");
    CHECK(!care.lightbar.state.zones.rgb_on);
    end();
}

static void test_lightbar_presets(void) {
    begin(1, false);
    gadgets_search(&care);
    take_notes(&arena);
    request((Request){.kind = REQUEST_APPLY_LIGHTBAR_PRESET, .lightbar_preset.name = "night"});
    EXPECT("front 30% 3000K; glow 1 196,167,231; light bar Night; ");
    request((Request){.kind = REQUEST_APPLY_LIGHTBAR_PRESET, .lightbar_preset.name = "none such"});
    EXPECT("");
    request((Request){.kind = REQUEST_LIGHTBAR_BRIGHTNESS, .lightbar_brightness.percent = 10});
    take_notes(&arena);
    request((Request){.kind = REQUEST_SAVE_LIGHTBAR_PRESET, .lightbar_preset.name = "Reading"});
    EXPECT("light bar Reading; message Updated Light Bar preset \"Reading\"; ");
    request((Request){.kind = REQUEST_SAVE_LIGHTBAR_PRESET, .lightbar_preset.name = "none such"});
    EXPECT("error There is no Light Bar preset \"none such\"; ");
    end();

    begin(1, false); // it was saved
    gadgets_search(&care);
    take_notes(&arena);
    request((Request){.kind = REQUEST_APPLY_LIGHTBAR_PRESET, .lightbar_preset.name = "Reading"});
    EXPECT("front 10% 2900K; glow 1 196,167,231; light bar Reading; ");
    request((Request){.kind = REQUEST_RESET_LIGHTBAR_PRESET, .lightbar_preset.name = "Reading"});
    EXPECT("front 80% 4500K; glow 1 0,0,0; light bar Reading; ");
    // A folder is in the way of the file.
    const char *file = config_path(&arena, "lightbar_presets.json");
    CHECK(remove_file(file) && make_dirs(file, NULL));
    request((Request){.kind = REQUEST_RESET_LIGHTBAR_PRESET, .lightbar_preset.name = "Reading"});
    const char *told = take_notes(&arena);
    CHECK(str_starts(told, "error Couldn't save preset: "));
    CHECK(strstr(told, "light bar Reading; "));
    remove_folder(&arena, file);
    end();
}

static void test_unplugged_lightbar(void) {
    static const Request OFF = {.kind = REQUEST_LIGHTBAR_BRIGHTNESS};
    begin(0, false);
    request(OFF);
    EXPECT("light bar gone; error Light bar not found; ");
    usb.lightbars = 1;
    request(OFF);
    EXPECT("front off; light bar none; ");
    usb.failures = 1; // it was unplugged and came back
    request(OFF);
    EXPECT("front off; light bar none; ");
    usb.failures = 2;
    request(OFF);
    EXPECT("light bar gone; error Light bar update failed: broken pipe; ");
    request(OFF);
    take_notes(&arena);
    usb.failures = 1;
    usb.lightbars = 0;
    request(OFF);
    EXPECT("light bar gone; error Light bar disconnected; ");
    CHECK(!usb.open && gadgets_need_search(&care));
    end();
}

// ---- its rules

static void follow(const char *foreground) {
    RunningApps running = {.foreground = foreground, .processes.arena = &arena};
    list_push(&running.processes, "desktop");
    gadgets_follow_rules(&care, &running);
}

static void test_lightbar_programs(void) {
    LightbarProgram programs[] = {{"editor", "Reading", false},
                                  {" GAME.exe ", "Gaming", true},
                                  {"top", "Night", true},
                                  {" ", "Movie", true}};
    Request r = {.kind = REQUEST_LIGHTBAR_RULES};
    r.lightbar_rules = (LightbarRules){
        .trigger = BAR_BY_PROGRAM, .programs = programs, .program_count = COUNT(programs)};
    begin(1, false);
    gadgets_search(&care);
    take_notes(&arena);
    CHECK(!gadgets_need_programs(&care));
    request(r);
    EXPECT("light bar rules 4; ");
    CHECK(gadgets_need_programs(&care) && gadgets_need_lightbar_rules(&care));
    follow("game");
    EXPECT("front 60% 5500K; glow 4 235,111,146; light bar Gaming; ");
    follow("game");
    EXPECT("");
    follow("editor"); // "top" is in "desktop"
    EXPECT("front 30% 3000K; glow 1 196,167,231; light bar Night; ");

    // By time of day. One slot from midnight to midnight is always in effect.
    LightbarSlot slot = {0, 0, 0, 0, "Movie", true};
    r.lightbar_rules = (LightbarRules){.trigger = BAR_BY_TIME, .slots = &slot, .slot_count = 1};
    request(r);
    CHECK(!gadgets_need_programs(&care) && gadgets_need_lightbar_rules(&care));
    if (slot_contains(&slot, 0) && slot_contains(&slot, 1439)) {
        gadgets_follow_rules(&care, NULL);
        gadgets_follow_rules(&care, NULL);
        CHECK_TEXT(care.lightbar.chosen_preset, "Movie");
    }
    request((Request){.kind = REQUEST_LIGHTBAR_RULES});
    CHECK(!gadgets_need_lightbar_rules(&care));
    end();
}

// What the rules want comes as soon as the light bar takes it, and only the first failure is told.
static void test_rules_after_a_failure(void) {
    LightbarProgram program = {"game", "Gaming", true};
    Request r = {.kind = REQUEST_LIGHTBAR_RULES};
    r.lightbar_rules = (LightbarRules){
        .trigger = BAR_BY_PROGRAM, .programs = &program, .program_count = 1};
    begin(1, false);
    gadgets_search(&care);
    request(r);
    take_notes(&arena);
    usb.failures = 2;
    follow("game");
    EXPECT("light bar gone; error Light bar update failed: broken pipe; ");
    follow("game"); // nothing to write to until it was found again
    EXPECT("");
    usb.failures = 2;
    gadgets_search(&care);
    follow("game");
    EXPECT("light bar none; light bar gone; ");
    gadgets_search(&care);
    follow("game");
    EXPECT("light bar none; front 60% 5500K; glow 4 235,111,146; light bar Gaming; ");
    follow("game");
    EXPECT("");

    // Unplugged and back, it has to be shown its preset again.
    usb.failures = 1;
    usb.lightbars = 0;
    request((Request){.kind = REQUEST_LIGHTBAR_BRIGHTNESS, .lightbar_brightness.percent = 40});
    usb.lightbars = 1;
    gadgets_search(&care);
    take_notes(&arena);
    follow("game");
    EXPECT("front 60% 5500K; glow 4 235,111,146; light bar Gaming; ");

    // The app hears which rules are in use still.
    const char *file = config_path(&arena, "lightbar_auto.json");
    CHECK(remove_file(file) && make_dirs(file, NULL));
    request((Request){.kind = REQUEST_LIGHTBAR_RULES});
    const char *told = take_notes(&arena);
    CHECK(str_starts(told, "error Couldn't save Light Bar automation: "));
    CHECK(strstr(told, "; light bar rules 1; "));
    remove_folder(&arena, file);
    request((Request){.kind = REQUEST_LIGHTBAR_RULES});
    end();
}

static void test_off_with_screen(void) {
    begin(1, false);
    gadgets_search(&care);
    request((Request){.kind = REQUEST_LIGHTBAR_BRIGHTNESS, .lightbar_brightness.percent = 40});
    request((Request){.kind = REQUEST_LIGHTBAR_RULES, .lightbar_rules.off = BAR_OFF_WITH_SCREEN});
    take_notes(&arena);
    CHECK(gadgets_need_lightbar_rules(&care));
    gadgets_follow_rules(&care, NULL);
    EXPECT("");
    wires[0].values[VCP_POWER].current = 4;
    gadgets_follow_rules(&care, NULL);
    EXPECT("front off; glow 1 0,0,0; ");
    gadgets_follow_rules(&care, NULL);
    EXPECT("");
    wires[0].values[VCP_POWER].current = 1;
    gadgets_follow_rules(&care, NULL);
    EXPECT("front 40% 4600K; glow 1 0,0,0; light bar none; ");
    wires[0].is_silent = true; // that does not say it is off
    gadgets_follow_rules(&care, NULL);
    EXPECT("");

    // It was plugged in anew when the screen went off, and did not answer at once.
    wires[0].is_silent = false;
    wires[0].values[VCP_POWER].current = 5;
    usb.failures = 2;
    gadgets_follow_rules(&care, NULL);
    EXPECT("light bar gone; error Light bar update failed: broken pipe; ");
    gadgets_search(&care);
    gadgets_follow_rules(&care, NULL);
    EXPECT("light bar none; front off; glow 1 0,0,0; ");
    // Without the rule nothing else would light it again.
    request((Request){.kind = REQUEST_LIGHTBAR_BRIGHTNESS, .lightbar_brightness.percent = 40});
    take_notes(&arena);
    request((Request){.kind = REQUEST_LIGHTBAR_RULES});
    EXPECT("front 40% 4600K; glow 1 0,0,0; light bar none; light bar rules 0; ");
    end();
}

// ---- the dial

static void test_dial(void) {
    begin(0, true);
    gadgets_search(&care);
    take_notes(&arena);
    request((Request){.kind = REQUEST_DIAL_VIBRATION, .dial_vibration.on = true});
    EXPECT("write dial 5 1; dial AsusRadial; ");
    CHECK(value_of(0, VCP_DIAL_OWNER) == 0x0100);
    request((Request){.kind = REQUEST_DIAL_MODE, .dial_mode = DIAL_OSD});
    EXPECT("write dial 3 3; dial CaliContrO; ");
    CHECK(value_of(0, VCP_DIAL_OWNER) == 0x0101);

    // Turned to the right, and pressed after that.
    usb.input_count = 2;
    memcpy(usb.input[1], (const u8[]){0x0B, 0, 1, 0, 0}, 5);
    memcpy(usb.input[0], (const u8[]){0x0B, 1, 0, 0, 0}, 5);
    gadgets_read_dial(&care, &menu);
    CHECK(!usb.input_count && value_of(0, VCP_OSD_KEYS) == MENU_ENTER);
    EXPECT("");

    usb.failures = 1;
    request((Request){.kind = REQUEST_DIAL_MODE, .dial_mode = DIAL_ASUS});
    EXPECT("write dial 3 2; dial AsusRadial; ");
    usb.failures = 2;
    request((Request){.kind = REQUEST_DIAL_MODE, .dial_mode = DIAL_ASUS});
    EXPECT("dial gone; error Dial mode change failed: broken pipe; ");
    usb.failures = 2;
    request((Request){.kind = REQUEST_DIAL_VIBRATION});
    EXPECT("dial gone; error Dial haptic toggle failed: broken pipe; ");

    gadgets_search(&care);
    EXPECT("dial AsusRadial; ");
    usb.has_dial = false;
    gadgets_read_dial(&care, &menu);
    EXPECT("dial gone; ");
    gadgets_read_dial(&care, &menu);
    request((Request){.kind = REQUEST_DIAL_VIBRATION});
    EXPECT("");
    CHECK(gadgets_need_search(&care) && !usb.open);
    end();
}

int main(void) {
    const char *home = use_private_home(&arena);
    test_search();
    test_pause_between_searches();
    test_lightbar_requests();
    test_lightbar_presets();
    test_unplugged_lightbar();
    test_lightbar_programs();
    test_rules_after_a_failure();
    test_off_with_screen();
    test_dial();
    remove_folder(&arena, home);
    arena_release(&arena);
    return failures != 0;
}
