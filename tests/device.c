// Light bar, ASUS Dial, ZenScreen battery care, firmware checks and factory colour reports, on
// stand-ins for the devices and the server.
#include "base/buf.h"
#include "base/clock.h"
#include "base/config.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/sha256.h"
#include "base/text.h"
#include "base/utf16.h"
#include "bus/http.h"
#include "gadgets/dial.h"
#include "gadgets/lightbar.h"
#include "monitor/battery_care.h"
#include "monitor/dial_owner.h"
#include "monitor/firmware_version.h"
#include "online/color_report.h"
#include "online/firmware.h"
#include "saved/lightbar_presets.h"
#include "saved/lightbar_rules.h"
#include <math.h>
#include <stdatomic.h>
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

// ---- stand-in: USB devices

enum { WRITES = 8 };
static struct {
    HidFilter wanted; // the filter of the last search
    size_t present, open;
    u8 writes[WRITES][LIGHTBAR_REPORT_LEN];
    size_t write_count;
    bool broken;        // every call fails
    u8 question[3];     // light bar: the last query
    u8 mode, vibration; // dial: its settings
    u8 setting;         // dial: the one asked for
} g_usb;

size_t hid_find(const HidFilter *f, Hid *out, size_t max) {
    g_usb.wanted = *f;
    size_t n = MIN(g_usb.present, max);
    for (size_t i = 0; i < n; i++)
        out[i] = (Hid){.path = "/dev/hidraw7", .serial = "S1"};
    if (n > 1) copy_text(out[1].path, sizeof out[1].path, "/dev/hidraw8");
    g_usb.open += n;
    return n;
}
void hid_close(Hid *h) {
    (void)h;
    g_usb.open--;
}
void hid_flush(Hid *h) {
    (void)h;
}
bool hid_write(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h;
    if (g_usb.broken) return fail(err, "unplugged");
    CHECK(len == LIGHTBAR_REPORT_LEN && g_usb.write_count < WRITES);
    memcpy(g_usb.writes[g_usb.write_count++ % WRITES], report, LIGHTBAR_REPORT_LEN);
    return true;
}

// The light bar answers a question once it was sent plain and then again with the top bit set.
bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err) {
    (void)h;
    if (g_usb.broken) return fail(err, "unplugged");
    CHECK(len == LIGHTBAR_REPORT_LEN && report[0] == 0xEC);
    if (report[1] & 0x80)
        CHECK(g_usb.question[1] == (report[1] & 0x7F) && g_usb.question[2] == report[2]);
    memcpy(g_usb.question, report, 3);
    return true;
}
bool hid_read_exact(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err) {
    (void)h;
    (void)timeout_ms;
    if (g_usb.broken) return fail(err, "unplugged");
    memset(buf, 0, len);
    switch (g_usb.question[1] << 8 | g_usb.question[2]) {
    case 0x8800: memcpy(buf + 2, " LB-1 ", 6); break;
    case 0x8200: break;             // no firmware text
    case 0xC201: buf[2] = 1; break; // overpower
    case 0xB101: white_duty(80, 5000, &buf[10], &buf[11]); break;
    case 0xB200: buf[6] = EFFECT_CYCLE; break;
    case 0xB100:
        buf[10] = 1;
        buf[11] = 2;
        buf[12] = 3;
        break;
    default: CHECK(!"a question the light bar knows");
    }
    return true;
}

bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err) {
    if (g_usb.broken || !str_eq(h->path, "/dev/hidraw7"))
        return fail(err, "not the dial"); // only the first device is one
    CHECK(len == 32 && report[0] == 0x0A);
    g_usb.setting = report[2];
    if (report[1] == 0xC0 && report[2] == 3) g_usb.mode = report[3];
    if (report[1] == 0xC0 && report[2] == 5) g_usb.vibration = report[3];
    return true;
}
bool hid_get_feature(Hid *h, u8 *report, size_t len, Err *err) {
    (void)h;
    (void)err;
    CHECK(len == 32 && report[0] == 0x0A);
    switch (g_usb.setting) {
    case 1:
        for (u8 i = 0; i < 8; i++)
            report[3 + i] = (u8)(0xA0 + i);
        break;
    case 2: memcpy(report + 3, "\0V1.02 ", 7); break;
    case 3: report[3] = g_usb.mode; break;
    case 5: report[3] = g_usb.vibration; break;
    }
    return true;
}
// ---- stand-in: a monitor

static struct {
    u16 firmware, mcu;
    Vcp owner;
    int owner_writes;
    bool dead;
} g_monitor;

bool monitor_firmware(Monitor *m, u16 *version) {
    (void)m;
    *version = g_monitor.firmware;
    return !g_monitor.dead;
}
bool monitor_mcu_firmware(Monitor *m, u16 *version) {
    (void)m;
    *version = g_monitor.mcu;
    return true;
}
bool monitor_get(Monitor *m, u8 code, Vcp *out, Err *err) {
    (void)m;
    CHECK(code == 0x0F);
    *out = g_monitor.owner;
    return !g_monitor.dead || fail(err, "no answer");
}
bool monitor_set(Monitor *m, u8 code, u16 value, Err *err) {
    (void)m;
    (void)err;
    CHECK(code == 0x0F && value == 0x0101);
    g_monitor.owner_writes++;
    return true;
}

// ---- stand-in: the web

static const char *const *g_online; // addresses that exist, up to a NULL
static atomic_int g_asking, g_asking_most, g_asked;
static const char *g_answer;
static char g_posted[256];

bool http_exists(const char *url, u32 timeout_s) {
    (void)timeout_s;
    int now = atomic_fetch_add(&g_asking, 1) + 1, most = atomic_load(&g_asking_most);
    while (now > most && !atomic_compare_exchange_weak(&g_asking_most, &most, now)) {
    }
    atomic_fetch_add(&g_asked, 1);
    sleep_ms(1);
    bool found = false;
    for (const char *const *u = g_online; u && *u; u++)
        found |= str_eq(*u, url);
    atomic_fetch_sub(&g_asking, 1);
    return found;
}
bool http_download(const char *url, const char *dest, u32 timeout_s, Sha256 *hash, Err *err) {
    (void)url;
    (void)timeout_s;
    CHECK(!hash);
    return write_text(dest, "zip", err);
}
char *http_post_json(Arena *a, const char *url, const char *body, const HttpHeader *headers,
                     size_t count, u32 timeout_s, Err *err) {
    (void)timeout_s;
    (void)err;
    CHECK(str_starts(url, "https://proart-record.azurewebsites.net/") && count == 1
          && str_eq(headers[0].name, "x-functions-key"));
    snprintf(g_posted, sizeof g_posted, "%s %s", headers[0].value, body);
    return str_dup(a, g_answer);
}

// ---- light bar

static void test_white_light(void) {
    // Every state the device can be in reads as a sensible brightness and colour temperature.
    bool sensible = true;
    for (int cool = 0; cool < 256; cool++) {
        for (int warm = 0; warm < 256; warm++) {
            u8 brightness;
            u16 kelvin;
            bool on = duty_to_white((u8)cool, (u8)warm, &brightness, &kelvin);
            sensible &= on == (cool || warm)
                        && (on ? brightness >= 1 && brightness <= 100 : brightness == 0);
            sensible &= kelvin >= 2700 && kelvin <= 6500;
            if (cool == warm)
                sensible &= kelvin == 4600;
            else if (!cool || !warm)
                sensible &= kelvin == (cool ? 6500 : 2700);
        }
    }
    CHECK(sensible);
    // Every setting stays within the power limit and reads back as what was set, apart from
    // rounding.
    bool conserved = true, monotonic = true, close = true;
    int last_total = 0;
    for (int b = 0; b <= 100; b++) {
        int total = (int)round(b * 0.7 / 100.0 * 255.0), last_cool = 0;
        monotonic &= total >= last_total;
        last_total = total;
        for (int k = 2700; k <= 6500; k++) {
            u8 cool, warm, brightness;
            u16 kelvin;
            white_duty((u8)b, (u16)k, &cool, &warm);
            conserved &= cool + warm == total && total <= 179;
            monotonic &= cool >= last_cool;
            last_cool = cool;
            if (!duty_to_white(cool, warm, &brightness, &kelvin)) {
                close &= b == 0;
                continue;
            }
            close &= abs(brightness - b) <= 1
                     && abs(kelvin - k) <= (int)ceil(3800.0 / (2.0 * total)) + 1;
        }
    }
    CHECK(conserved && monotonic && close);
    static const int OUTSIDE[][4] = {
        {255, 6500, 100, 6500}, {50, 0, 50, 2700}, {50, 10000, 50, 6500}};
    for (size_t i = 0; i < COUNT(OUTSIDE); i++) {
        u8 got[2], want[2];
        white_duty((u8)OUTSIDE[i][0], (u16)OUTSIDE[i][1], &got[0], &got[1]);
        white_duty((u8)OUTSIDE[i][2], (u16)OUTSIDE[i][3], &want[0], &want[1]);
        CHECK(!memcmp(got, want, 2));
    }
}

static void check_write(int line, size_t i, bool front, u8 effect, u8 r, u8 g, u8 b) {
    u8 want[LIGHTBAR_REPORT_LEN] = {0xEC, 0x35, front, 0, 0, effect, 0, 0, 1, r, g, b};
    if (i < g_usb.write_count && !memcmp(want, g_usb.writes[i], sizeof want)) return;
    g_failures++;
    printf("%s:%d: report %zu is not what the light bar expects\n", __FILE__, line, i);
}

static void test_lightbar_commands(Arena *a) {
    Hid bars[LIGHTBAR_MAX];
    g_usb.present = 1;
    CHECK(lightbar_find(bars) == 1 && g_usb.wanted.vid == 0x0B05 && g_usb.wanted.pid == 0x1AC8
          && g_usb.wanted.min_output_len == 65);
    LightbarZones z = lightbar_default_zones();
    z.front_on = z.rgb_on = true;
    z.effect = EFFECT_RAINBOW;
    u8 cool, warm;
    white_duty(70, 4600, &cool, &warm);
    CHECK(lightbar_apply(&bars[0], &z, NULL) && g_usb.write_count == 2);
    check_write(__LINE__, 0, true, 1, cool, warm, 0);
    check_write(__LINE__, 1, false, 5, 196, 167, 231);
    g_usb.write_count = 0;
    z.brightness = 0; // on, but at 0%, is off
    z.rgb_on = false;
    CHECK(lightbar_apply(&bars[0], &z, NULL) && lightbar_off(&bars[0], NULL)
          && g_usb.write_count == 4);
    for (size_t i = 0; i < 4; i++)
        check_write(__LINE__, i, i % 2 == 0, 1, 0, 0, 0);
    g_usb.write_count = 0;

    LightbarState s;
    lightbar_state(&bars[0], a, &s);
    CHECK_TEXT(
        json_text(a, lightbar_state_json(a, &s), false),
        "{\"path\":\"/dev/hidraw7\",\"serial\":\"S1\",\"model\":\"LB-1\",\"firmware\":null,\"overpower\":true,"
        "\"front_on\":true,"
        "\"brightness\":80,\"kelvin\":5012,\"rgb_on\":true,\"effect\":\"Cycle\",\"r\":1,\"g\":2,\"b\":3}");
    g_usb.broken = true;
    Err err;
    CHECK(!lightbar_apply(&bars[0], &z, &err) && str_eq(err.msg, "unplugged"));
    lightbar_state(&bars[0], a, &s); // what cannot be read keeps its default
    CHECK(!s.model && !s.overpower && !s.zones.front_on && !s.zones.rgb_on
          && s.zones.brightness == 70 && s.zones.r == 196);
    g_usb.broken = false;

    static const struct {
        const char *text;
        int effect;
    } WORDS[] = {{" Breathing", 2}, {"STROBE", 3}, {"color-cycle", 4}, {"rain", 0}, {"", 0}};
    for (size_t i = 0; i < COUNT(WORDS); i++) {
        Effect e = 0;
        CHECK(effect_parse(WORDS[i].text, &e) == (WORDS[i].effect != 0)
              && (int)e == WORDS[i].effect);
    }
}

static void test_lightbar_files(Arena *a) {
    LightbarPresets p = lightbar_presets_load(a, "S1");
    CHECK(p.count == 7 && str_eq(p.at[0].name, "Reading"));
    p.count = 1;
    CHECK(lightbar_presets_save("S1", &p, NULL) && lightbar_presets_save(NULL, &p, NULL));
    CHECK(lightbar_presets_load(a, "S1").count == 1 && lightbar_presets_load(a, " ").count == 1
          && lightbar_presets_load(a, "S2").count == 7);
    static const char ONE[] =
        "\"front_on\": true,\n      \"brightness\": 80,\n      \"kelvin\": 4500,\n      \"rgb_on\": false,\n"
        "      \"effect\": \"Static\",\n      \"r\": 0,\n      \"g\": 0,\n      \"b\": 0\n    }\n  ]";
    CHECK_TEXT(
        read_text(a, config_path(a, "lightbar_presets.json")),
        str_fmt(
            a,
            "{\n  \"S1\": [\n    {\n      \"name\": \"Reading\",\n      %s,\n  \"default\": [\n    {\n      \"name\": \"Reading\",\n      %s\n}",
            ONE, ONE));

    CHECK(write_text(
        config_path(a, "lightbar_auto.json"),
        "{\"mode\":\"schedule\",\"auto_off\":\"follow-suspend\",\"schedule_slots\":[{"
        "\"start_hour\":22,\"start_min\":0,\"end_hour\":6,\"end_min\":30,\"preset_name\":\"Night\","
        "\"enabled\":true}]}",
        NULL));
    LightbarConfig c = lightbar_config_load(a);
    CHECK(c.mode == BAR_AUTO_SCHEDULE && c.auto_off == BAR_OFF_WITH_SUSPEND && c.slot_count == 1
          && lightbar_config_save(&c, NULL));
    CHECK_TEXT(
        read_text(a, config_path(a, "lightbar_auto.json")),
        "{\n  \"mode\": \"schedule\",\n  \"auto_off\": \"follow-suspend\",\n  \"app_rules\": [],\n"
        "  \"schedule_slots\": [\n    {\n"
        "      \"start_hour\": 22,\n      \"start_min\": 0,\n      \"end_hour\": 6,\n      \"end_min\": 30,\n"
        "      \"preset_name\": \"Night\",\n      \"enabled\": true\n    }\n  ]\n}");
    CHECK(write_text(config_path(a, "lightbar_auto.json"),
                     "{\"mode\":\"sometimes\",\"auto_off\":\"none\"}", NULL));
    CHECK(lightbar_config_load(a).mode == BAR_AUTO_NONE);
}

static void test_lightbar_slots(void) {
    LightbarSlot night = {22, 0, 6, 30, "Night", true}, day = {6, 0, 7, 0, "Day", true},
                 never = {8, 0, 8, 0, "Never", true};
    LightbarSlot slots[] = {never, night, day};
    LightbarConfig c = {.mode = BAR_AUTO_SCHEDULE, .slots = slots, .slot_count = COUNT(slots)};
    bool right = true;
    for (int now = 0; now < 1440; now++) {
        const LightbarSlot *want = now >= 22 * 60 || now < 6 * 60 + 30 ? &slots[1]
                                   : now < 7 * 60                      ? &slots[2]
                                                                       : NULL;
        right &= lightbar_active_slot(&c, now / 60, now % 60) == want;
    }
    CHECK(right && !slot_contains(&night, 1440) && !slot_contains(&night, -1));
    c.mode = BAR_AUTO_APPS;
    CHECK(!lightbar_active_slot(&c, 23, 0));
}

// ---- dial

static int bits_in(int value) {
    int n = 0;
    for (; value; value >>= 1)
        n += value & 1;
    return n;
}

static void test_dial_reports(void) {
    static const i16 TURNS[] = {INT16_MIN, -1, 0, 1, INT16_MAX};
    static const int KNOWN = 1 << 0 | 1 << 2 | 1 << 3 | 1 << 4 | 1 << 5 | 1 << 6 | 1 << 8 | 1 << 10
                             | 1 << 11;
    bool right = true;
    for (size_t t = 0; t < COUNT(TURNS); t++) {
        for (int buttons = 0; buttons < 65536; buttons++) {
            u8 center = (u8)buttons, keys = (u8)(buttons >> 8);
            DialAction actions[DIAL_MAX_ACTIONS], same[DIAL_MAX_ACTIONS];
            u8 report[] = {0x0B, center, (u8)TURNS[t], (u8)((u16)TURNS[t] >> 8), keys};
            size_t n = dial_parse_report(report, sizeof report, actions);
            right &= (int)n == bits_in(center & 0x1F) + (TURNS[t] != 0) + bits_in(keys & 0x1E);
            for (size_t i = 0; i < n; i++)
                right &= KNOWN >> actions[i] & 1;
            right &= dial_parse_report(report + 1, 4, same) == n
                     && !memcmp(actions, same,
                                n * sizeof *same); // some systems leave out the report number
        }
    }
    CHECK(right);
    DialAction actions[DIAL_MAX_ACTIONS];
    for (size_t len = 0; len < 4; len++)
        CHECK(!dial_parse_report((const u8[]){0x0B, 0xFF, 0xFF, 0xFF}, len, actions));
}

static void test_dial(Arena *a) {
    Hid dial;
    DialInfo info;
    g_usb.present = 0;
    CHECK(!dial_open(&dial));
    g_usb.present = 1;
    g_usb.open = 0;
    g_usb.mode = DIAL_ASUS;
    CHECK(dial_open(&dial) && g_usb.open == 1 && g_usb.wanted.pid == 0x1CE0
          && g_usb.wanted.min_feature_len == 32);
    CHECK(dial_set_vibration(&dial, true, NULL) && dial_set_mode(&dial, DIAL_CALIBRATION, NULL)
          && dial_info(&dial, &info, NULL));
    CHECK_TEXT(
        json_text(a, dial_info_json(a, &dial, &info), false),
        "{\"path\":\"/dev/hidraw7\",\"firmware\":\"V1.02\",\"uuid\":\"A0A1A2A3A4A5A6A7\",\"mode\":\"Calibration\","
        "\"vibration\":true}");
    g_usb.mode = 9; // unknown modes show as the monitor's own menu
    CHECK(dial_info(&dial, &info, NULL) && info.mode == DIAL_OSD);

    g_usb.broken = true;
    Err err;
    CHECK(!dial_info(&dial, &info, &err) && str_eq(err.msg, "not the dial"));
    g_usb.broken = false;

    static const struct {
        const char *text;
        int mode;
    } WORDS[] = {{"ms", 1}, {"ASUS-radial ", 2}, {"osd", 3}, {"cal", 4}, {"x", 0}, {"", 0}};
    for (size_t i = 0; i < COUNT(WORDS); i++) {
        DialMode m = 0;
        CHECK(dial_mode_parse(WORDS[i].text, &m) == (WORDS[i].mode != 0)
              && (int)m == WORDS[i].mode);
    }
}

// The dial of a monitor is handed over only when the monitor offers that and has not done it yet.
static void test_dial_owner(void) {
    Monitor m = {0};
    static const struct {
        Vcp owner;
        int writes;
    } OWNERS[] = {{{0x0100, 0x0101}, 1}, {{0x0001, 0x0101}, 0}, {{0x0100, 0x0100}, 0}};
    for (size_t i = 0; i < COUNT(OWNERS); i++) {
        g_monitor.owner = OWNERS[i].owner;
        g_monitor.owner_writes = 0;
        CHECK(monitor_claim_dial(&m) && g_monitor.owner_writes == OWNERS[i].writes);
    }
    g_monitor.dead = true;
    CHECK(!monitor_claim_dial(&m));
    g_monitor.dead = false;
}

static void test_dial_actions(void) {
    static const struct {
        u8 report[5];
        DialAction actions[3];
        size_t count;
    } CASES[] = {
        {{0x0B, 0x01, 0xFF, 0xFF, 0x00}, {DIAL_ENTER, DIAL_LEFT}, 2},
        {{0x0B, 0x00, 0x01, 0x00, 0x00}, {DIAL_RIGHT}, 1},
        {{0x0B, 0x00, 0x00, 0x00, 0x02}, {DIAL_INPUT}, 1},
        {{0x0B, 0x00, 0x00, 0x00, 0x00}, {0}, 0},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        DialAction actions[DIAL_MAX_ACTIONS];
        CHECK(dial_parse_report(CASES[i].report, 5, actions) == CASES[i].count);
        for (size_t k = 0; k < CASES[i].count; k++)
            CHECK(actions[k] == CASES[i].actions[k]);
    }
}

// ---- ZenScreen

static const char *step(Arena *a, const ZenConfig *c, ZenState *s, int battery, int pd_in,
                        int brightness, HostPower host) {
    static const u16 LEVELS[] = {0x0100, 0x0500, 0x0F00};
    ZenAction actions[ZEN_MAX_ACTIONS];
    OptU16 none = {0};
    size_t n = zen_battery_step(c, s, battery < 0 ? none : SOME_U16(battery),
                                pd_in < 0 ? none : SOME_U16(pd_in), LEVELS, COUNT(LEVELS),
                                brightness < 0 ? none : SOME_U16(brightness), host, actions);
    Buf b = {.arena = a};
    static const char *const NAMES[] = {
        [ZEN_BRIGHTNESS] = "brightness", [ZEN_PD_IN] = "in", [ZEN_PD_OUT] = "out"};
    for (size_t i = 0; i < n; i++)
        buf_fmt(&b, "%s%s %X", i ? ", " : "", NAMES[actions[i].what], actions[i].value);
    return buf_str(&b);
}

static void test_zenscreen(Arena *a) {
    const HostPower mains = {.on_ac = true}, low = {.has_battery = true, .percent = 20},
                    half = {.has_battery = true, .percent = 45};
    ZenState s = {0};
    ZenConfig c = {.battery_mode = true, .battery_threshold = 25, .stop_pd_out_threshold = 20};
    CHECK_TEXT(step(a, &c, &s, 20, 0, 80, mains), "brightness 32");
    CHECK_TEXT(step(a, &c, &s, -1, 0, 50, mains), ""); // unreadable: nothing changes
    CHECK_TEXT(step(a, &c, &s, 20, 0x0F00, 50, mains), "brightness 50"); // plugged in
    CHECK_TEXT(step(a, &c, &s, 20, 0, 40, mains), "");                   // already darker than half
    c.battery_mode = false;
    CHECK_TEXT(step(a, &c, &s, 20, 0, 40, mains), "");

    c.optimized_charging = true;
    CHECK_TEXT(step(a, &c, &s, 81, 0x0F00, 80, mains), "in 100, in 0");
    CHECK_TEXT(step(a, &c, &s, 75, 0, 80, mains), "");
    CHECK_TEXT(step(a, &c, &s, 70, 0, 80, mains), "in F00");
    c.optimized_charging = false;

    c.balanced_laptop_battery = true;
    CHECK_TEXT(step(a, &c, &s, 50, 0x0F00, 80, low), "in 0");
    CHECK_TEXT(step(a, &c, &s, 50, 0, 80, half), "in 500");
    CHECK_TEXT(step(a, &c, &s, 50, 0x0500, 80, mains), "in F00");
    c.balanced_laptop_battery = false;

    c.stop_pd_out = true;
    CHECK_TEXT(step(a, &c, &s, 20, 0, 80, mains), "out 0");
    CHECK_TEXT(step(a, &c, &s, 25, 0, 80, mains), "");
    CHECK(s.pd_out_stopped);
    CHECK_TEXT(step(a, &c, &s, 26, 0, 80, mains), "");
    CHECK(!s.pd_out_stopped);

    // Turning a feature off always lets go of what it changed, and the input power never gets
    // contradicting orders.
    for (int i = 0; i < 20000; i++) {
        c = (ZenConfig){.battery_mode = random_below(3),
                        .optimized_charging = random_below(3),
                        .balanced_laptop_battery = random_below(2),
                        .stop_pd_out = random_below(2),
                        .battery_threshold = (u8)random_below(256),
                        .stop_pd_out_threshold = (u8)random_below(256)};
        static const int INPUTS[] = {-1, 0, 0x0100, 0x0500, 0x0F00};
        const char *done = step(
            a, &c, &s, (int)random_below(102) - 1, INPUTS[random_below(5)],
            (int)random_below(102) - 1,
            (HostPower){random_below(2), random_below(4), (u8)random_below(101)});
        const char *first = strstr(done, "in "), *second = first ? strstr(first + 1, "in ") : NULL;
        bool released = (c.battery_mode || (!s.battery_mode_active && !s.saved_brightness.ok))
                        && (c.optimized_charging || (!s.charging_paused && !s.saved_pd_in.ok))
                        && (c.stop_pd_out || !s.pd_out_stopped);
        if (!released || (second && !str_starts(first, "in 100, in 0"))) {
            CHECK(!"battery care keeps its promises");
            return;
        }
    }
}

static void test_zenscreen_file(Arena *a) {
    CHECK(write_text(config_path(a, "zenscreen.json"), "{\"battery_mode\":true}", NULL));
    ZenConfig c = zen_config_load();
    CHECK(c.battery_mode && c.battery_threshold == 20 && zen_config_save(&c, NULL));
    CHECK_TEXT(
        read_text(a, config_path(a, "zenscreen.json")),
        "{\n  \"battery_mode\": true,\n  \"battery_threshold\": 20,\n  \"optimized_charging\": false,\n"
        "  \"balanced_laptop_battery\": false,\n"
        "  \"stop_pd_out\": false,\n  \"stop_pd_out_threshold\": 20,\n  \"auto_dim\": false,\n"
        "  \"reduce_refresh_on_battery\": false\n}");
}

// ---- firmware

static bool is_newer(Firmware a, Firmware b) {
    return a.version != b.version ? a.version > b.version : a.mcu > b.mcu;
}

static void test_firmware_candidates(Arena *a) {
    static const u16 VERSIONS[] = {0, 1, 99, 100, 101, 195, 199, 65520, 65535};
    static const u16 MCUS[] = {0, 1, 300, 65530};
    bool newer = true, ordered = true;
    for (size_t v = 0; v < COUNT(VERSIONS); v++) {
        for (size_t m = 0; m < COUNT(MCUS); m++) {
            Firmware installed = {VERSIONS[v], MCUS[m]};
            size_t n;
            FirmwareFile *files = firmware_candidates(a, "PA32UCXR", installed, &n);
            if (installed.version < 100) installed.version += 100;
            for (size_t i = 0; i < n; i++) {
                newer &= is_newer(files[i].firmware, installed);
                ordered &= !i || is_newer(files[i - 1].firmware, files[i].firmware);
            }
        }
    }
    CHECK(newer && ordered);
    size_t n;
    FirmwareFile *plain = firmware_candidates(a, "PA278QV", (Firmware){.version = 5}, &n);
    CHECK(n == 10 && plain[0].firmware.version == 115 && plain[9].firmware.version == 106);
    CHECK_TEXT(
        firmware_url(a, "ROG PG32", (Firmware){105, 0}),
        "https://dlcdnets.asus.com/pub/ASUS/LCD%20Monitors/ROG%20PG32/ASUS_ROG%20PG32_MCM105.zip");
    CHECK_TEXT(
        firmware_url(a, "PA32UCXR", (Firmware){105, 7}),
        "https://dlcdnets.asus.com/pub/ASUS/LCD%20Monitors/PA32UCXR/ASUS_PA32UCXR_MCM105.7.zip");
}

static void test_firmware_check(Arena *a) {
    static const char MODEL[] = "PA32UCXR";
    const Firmware installed = {3, 7};
    FirmwareCheck c = firmware_check(a, MODEL, installed);
    CHECK(c.up_to_date && !c.url && c.installed.version == 3 && atomic_load(&g_asked) == 240);
    CHECK(atomic_load(&g_asking_most) > 1 && atomic_load(&g_asking_most) <= 6);
    CHECK_TEXT(
        json_text(a, firmware_json(a, &c, "MCE003"), false),
        "{\"model\":\"PA32UCXR\",\"current_fw\":3,\"current_fw_label\":\"MCE003\",\"current_mcu\":7,"
        "\"latest_fw\":null,\"latest_mcu\":null,"
        "\"download_url\":null,\"up_to_date\":true}");
    // The newest one wins, whichever answer comes first.
    const char *online[] = {firmware_url(a, MODEL, (Firmware){104, 0}),
                            firmware_url(a, MODEL, (Firmware){106, 8}),
                            firmware_url(a, MODEL, (Firmware){106, 0}),
                            firmware_url(a, MODEL, (Firmware){103, 9}), NULL};
    g_online = online;
    for (int i = 0; i < 20; i++) {
        c = firmware_check(a, MODEL, installed);
        CHECK(!c.up_to_date && c.newest.version == 106 && c.newest.mcu == 8
              && str_eq(c.url, online[1]));
    }
    // Without a second controller only plain files count.
    c = firmware_check(a, MODEL, (Firmware){.version = 3});
    CHECK(c.newest.version == 106 && !c.newest.mcu && str_eq(c.url, online[2]));
    CHECK_TEXT(json_text(a, firmware_json(a, &c, "MCE003"), false),
               str_fmt(a,
                       "{\"model\":\"PA32UCXR\",\"current_fw\":3,\"current_fw_label\":\"MCE003\","
                       "\"current_mcu\":null,\"latest_fw\":106,\"latest_mcu\":null,"
                       "\"download_url\":\"%s\",\"up_to_date\":false}",
                       online[2]));
}

static void test_firmware_versions(void) {
    Monitor m = {.model = "PA32UCXR", .is_self_calibrating = true};
    g_monitor.firmware = 3;
    g_monitor.mcu = 7;
    u16 version, mcu;
    CHECK(monitor_firmware_versions(&m, &version, &mcu, NULL) && version == 3 && mcu == 7);
    m.is_self_calibrating = false;
    CHECK(monitor_firmware_versions(&m, &version, &mcu, NULL) && version == 3 && !mcu);
    g_monitor.dead = true;
    Err err;
    CHECK(!monitor_firmware_versions(&m, &version, &mcu, &err)
          && str_eq(err.msg, "couldn't read firmware version from PA32UCXR"));
    g_monitor.dead = false;

    static const struct {
        u16 version;
        const char *label;
    } LABELS[] = {{0, "MCE000"}, {98, "MCE098"}, {100, "MCE100"}, {105, "MCM105"}};
    for (size_t i = 0; i < COUNT(LABELS); i++) {
        char label[12];
        firmware_label(LABELS[i].version, label);
        CHECK_TEXT(label, LABELS[i].label);
    }
}

static void test_firmware_download(Arena *a) {
    static const char *const BAD[] = {"..%2Fevil.zip", "..",    ".",    "foo\\bar.zip",
                                      "a%5Cb.zip",     "",      "?q=1", "a:b.zip",
                                      "a\nb",          "%2E%2e"};
    Err err;
    for (size_t i = 0; i < COUNT(BAD); i++)
        CHECK(!firmware_filename(a, str_fmt(a, "https://dlcdnets.asus.com/pub/%s", BAD[i]), &err));
    CHECK_TEXT(firmware_filename(a, "https://dlcdnets.asus.com/pub/fw.zip?token=1#frag", &err),
               "fw.zip");
    CHECK_TEXT(firmware_download(a, "https://dlcdnets.asus.com/pub/fw.zip", config_dir(a), &err),
               config_path(a, "fw.zip"));
    CHECK(!firmware_download(a, "https://dlcdnets.asus.com/pub/..", config_dir(a), &err));
}

// ---- factory colour report

static bool is_about(double a, double b) {
    return fabs(a - b) < 1e-9;
}

static void test_gamut(void) {
    CHECK(is_about(gamut_coverage(SRGB_PRIMARIES, SRGB_PRIMARIES), 1.0));
    const Point reversed[] = {SRGB_PRIMARIES[2], SRGB_PRIMARIES[1], SRGB_PRIMARIES[0]};
    CHECK(is_about(gamut_coverage(SRGB_PRIMARIES, reversed), 1.0));
    const Point corner[] = {{0, 0}, {1, 0}, {0, 1}}, moved[] = {{0.5, 0}, {1.5, 0}, {0.5, 1}},
                star[] = {{0.6, 0.6}, {-0.1, 0.3}, {0.3, -0.1}};
    const Point far_away[] = {{5, 5}, {6, 5}, {6, 6}}, line[] = {{0, 0}, {1, 1}, {2, 2}},
                broken[] = {{NAN, 0.3}, {0.3, INFINITY}, {0.1, 0.1}};
    CHECK(is_about(gamut_coverage(corner, moved), 0.25) && is_about(polygon_area(corner, 3), 0.5));
    CHECK(is_about(gamut_coverage(corner, star),
                   0.4 * (1 - 1 / 25.0 - 2 / 28.0))); // each corner is cut off by another side
    CHECK(gamut_coverage(corner, far_away) == 0 && gamut_coverage(line, corner) == 0
          && gamut_coverage(corner, broken) == 0);
    CHECK(polygon_area(broken, 3) == 0 && polygon_area(corner, 2) == 0);
    Point none = xyz_to_xy(0, 0, 0);
    CHECK(none.x == 0 && none.y == 0);
}

static const char GOOD_ANSWER[] =
    "[{\"model\":\"PA32UCXR\",\"ssn_color_calibration\":\"S123456\",\"color_meter_model\":\"CA-410\","
    "\"start_time\":\"20260115103000\","
    "\"sdr_gamma\":\"2.21\",\"srgb_calibrated_gamma\":\"2.20\",\"srgb_cct\":\"6480,6502,6505\","
    "\"srgb_delta_e\":\"0.42,0.85,1.10,0.65,0.92,0.77\","
    "\"srgb_color_11_x\":\"0.4124\",\"srgb_color_11_y\":\"0.2126\",\"srgb_color_11_z\":\"0.0193\",\"srgb_color_15_x\":\"0.3576\","
    "\"srgb_color_15_y\":\"0.7152\",\"srgb_color_15_z\":\"0.1192\",\"srgb_color_19_x\":\"0.1805\",\"srgb_color_19_y\":\"0.0722\","
    "\"srgb_color_19_z\":\"0.9505\"}]";

static void test_color_report(Arena *a) {
    ColorReport r;
    Err err;
    CHECK(color_report_parse(a, GOOD_ANSWER, &r, &err));
    CHECK_TEXT(
        json_text(a, color_report_json(a, &r), false),
        "{\"model\":\"PA32UCXR\",\"serial\":\"S123456\",\"date\":\"20260115103000\",\"color_meter\":\"CA-410\","
        "\"srgb_gamma\":2.2,"
        "\"sdr_gamma\":2.21,\"srgb_cct\":6505,\"srgb_coverage_pct\":99.99643967902993,"
        "\"srgb_primaries\":[[0.6400744994567747,"
        "0.32997051063169336],[0.3,0.6],[0.1500166223404255,0.060006648936170214]],"
        "\"delta_e_values\":[0.42,0.85,1.1,0.65,0.92,0.77],"
        "\"delta_e_avg\":0.785,\"delta_e_max\":1.1,\"gray_cct\":[6480,6502,6505],\"gamut_pass\":true,"
        "\"cct_pass\":true,\"gamma_pass\":true}");
    const char *path = path_join(a, config_dir(a), "reports/report.html");
    CHECK(color_report_save(&r, path, &err));
    CHECK_TEXT(read_text(a, path), color_report_html(a, &r));
    static const struct {
        const char *text, *error;
    } BAD[] = {
        {"[]", "empty calibration report response"},
        {"", "unexpected color report format"},
        {"<html>", "unexpected color report format"},
        {"[{\"model\":[]}]", "invalid color report JSON: "},
        {"[{}", "invalid color report JSON: "},
        {"{\"sdr_gamma\":true}", "invalid color report JSON: "},
        {"[{},1]", "invalid color report JSON: "},
        {"[{},{\"srgb_cct\":{}}]", "invalid color report JSON: "},
    };
    for (size_t i = 0; i < COUNT(BAD); i++)
        CHECK(!color_report_parse(a, BAD[i].text, &r, &err) && str_starts(err.msg, BAD[i].error));
}

// The server does not stick to one type, and may send more than it is asked for.
static void test_loose_color_report(Arena *a) {
    ColorReport r;
    Err err;
    CHECK(color_report_parse(a,
                             " [{\"unknown\":[1],\"srgb_delta_e\":0.25,\"model\":27,"
                             "\"ssn_color_calibration\":true,\"srgb_cct\":\" 6400 ,x, 6600.4,\","
                             "\"start_time\":null,\"sdr_gamma\":\" 2.2 \","
                             "\"srgb_calibrated_gamma\":2},{\"model\":\"other\"}]",
                             &r, &err));
    CHECK_TEXT(r.model, "27");
    CHECK_TEXT(r.serial, "true");
    CHECK(!*r.date && !*r.color_meter && r.sdr_gamma == 2.2 && r.srgb_gamma == 2);
    CHECK(r.delta_e_count == 1 && r.delta_e[0] == 0.25 && r.delta_e_avg == 0.25);
    CHECK(r.gray_cct_count == 2 && r.gray_cct[0] == 6400 && r.srgb_cct == 6600);
    CHECK(r.cct_pass && r.gamma_pass && !r.gamut_pass);
}

// Text from the server ends up in a page people open, so it must not be able to add anything to it.
static void test_hostile_color_report(Arena *a) {
    ColorReport r;
    CHECK(color_report_parse(
        a,
        "{\"model\":\"<script>alert(1)</script>\",\"ssn_color_calibration\":\"S\\\"&'<>1\",\"color_meter_model\":null,"
        "\"start_time\":\"2026<img src=x>\",\"sdr_gamma\":\"NaN\",\"srgb_calibrated_gamma\":\"inf\","
        "\"srgb_cct\":\"NaN,inf,-5,6500\","
        "\"srgb_delta_e\":\"NaN,inf,-inf,0.5,1.2\",\"srgb_color_11_x\":\"NaN\","
        "\"srgb_color_11_y\":0.21}",
        &r, NULL));
    CHECK(!*r.color_meter && r.srgb_gamma == 0 && r.sdr_gamma == 0 && r.delta_e_count == 2
          && r.gray_cct_count == 1 && r.srgb_cct == 6500);
    r.srgb_gamma = NAN;
    r.delta_e_avg = INFINITY;
    r.delta_e = (double[]){NAN, INFINITY, -1.0, 2.5};
    r.delta_e_count = 4;
    const char *html = color_report_html(a, &r);
    CHECK(!strstr(html, "<script>") && !strstr(html, "<img") && strstr(html, "&lt;script&gt;"));
    CHECK(!str_findi(html, "nan") && !strstr(html, "inf"));
}

static double attribute(const char *tag, const char *name) {
    const char *at = strstr(tag, name);
    return at ? strtod(at + strlen(name), NULL) : NAN;
}

// Every bar stays inside the chart, however many there are.
static void test_color_bars(Arena *a) {
    double values[200];
    for (int i = 0; i < 200; i++)
        values[i] = i % 5 * 0.9 + 0.2;
    ColorReport r = {.model = "", .serial = "", .date = "", .color_meter = "", .delta_e = values};
    for (r.delta_e_count = 1; r.delta_e_count <= 200; r.delta_e_count++) {
        size_t bars = 0;
        for (const char *tag = color_report_html(a, &r); (tag = strstr(tag, "<rect "));
             tag++, bars++) {
            double x = attribute(tag, " x=\""), y = attribute(tag, " y=\""),
                   w = attribute(tag, " width=\""), h = attribute(tag, " height=\"");
            CHECK(w > 0 && x >= 19.95 && x + w <= 560.000001 && y >= 19.9 && y + h <= 160.1);
        }
        CHECK(bars == r.delta_e_count);
    }
}

static void test_color_fetch(Arena *a) {
    ColorReport r;
    Err err;
    CHECK(!color_report_fetch(a, " ", &r, &err)
          && str_eq(err.msg, "monitor serial number is unavailable"));
    CHECK(!color_report_fetch(a, "S1", &r, &err) && strstr(err.msg, "ASUS_PROART_REPORT_KEY"));
    CHECK(write_text(config_path(a, "proart_report_key.txt"), " secret\n", NULL));
    g_answer = GOOD_ANSWER;
    CHECK(color_report_fetch(a, " S1 ", &r, &err) && str_eq(r.model, "PA32UCXR"));
    CHECK_TEXT(g_posted, "secret {\"ssn\":[\"S1\"]}");
}

// ---- main

static void use_settings_folder(const char *folder) {
#ifdef _WIN32
    Arena t = {0};
    SetEnvironmentVariableW(L"APPDATA", utf16(&t, folder));
    SetEnvironmentVariableW(L"ASUS_PROART_REPORT_KEY", NULL);
    arena_release(&t);
#else
    setenv("XDG_CONFIG_HOME", folder, 1);
    unsetenv("ASUS_PROART_REPORT_KEY");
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
    const char *folder = str_fmt(&a, "%s/asusdisplay-test-device-%llu", temp_dir(&a),
                                 (unsigned long long)now_us());
    use_settings_folder(folder);
    test_white_light();
    test_lightbar_commands(&a);
    test_lightbar_files(&a);
    test_lightbar_slots();
    test_dial_reports();
    test_dial_actions();
    test_dial(&a);
    test_dial_owner();
    test_zenscreen(&a);
    test_zenscreen_file(&a);
    test_firmware_candidates(&a);
    test_firmware_check(&a);
    test_firmware_versions();
    test_firmware_download(&a);
    test_gamut();
    test_color_report(&a);
    test_loose_color_report(&a);
    test_hostile_color_report(&a);
    test_color_bars(&a);
    test_color_fetch(&a);
    remove_folder(&a, folder);
    arena_release(&a);
    return g_failures != 0;
}
