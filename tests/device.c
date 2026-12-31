// Light bar, ASUS Dial, firmware checks and factory colour reports, on
// stand-ins for the devices and the server.
#include "check.h"
#include "base/clock.h"
#include "base/config.h"
#include "base/sha256.h"
#include "online/http.h"
#include "gadgets/dial.h"
#include "gadgets/lightbar.h"
#include "monitor/codes.h"
#include "monitor/dial_owner.h"
#include "online/color_report.h"
#include "online/firmware.h"
#include <math.h>
#include <stdatomic.h>
#include <string.h>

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
    case 0xB200: buf[6] = GLOW_CYCLE; break;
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

// ---- stand-in: the wire to a monitor that has nothing but the code for the owner of the dial

struct Ddc {
    Vcp owner;
    int writes;
    bool is_dead;
};
bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    *out = d->owner;
    return (code == VCP_DIAL_OWNER && !d->is_dead) || fail(err, "no answer");
}
bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    (void)err;
    CHECK(code == VCP_DIAL_OWNER && value == 0x0101);
    d->writes++;
    return true;
}
char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    (void)d;
    (void)a;
    fail(err, "no capabilities");
    return NULL;
}
bool ddc_is_silent(const Ddc *d) {
    return d->is_dead;
}
void ddc_set_sleep_multiplier(Ddc *d, double multiplier) {
    (void)d, (void)multiplier;
}
void ddc_close(Ddc *d) {
    (void)d;
}

// ---- stand-in: the web

static const char *const *g_online; // addresses that exist, up to a NULL
static const char *g_failing;       // the one that gets no answer
static atomic_int g_asking, g_asking_most, g_asked;
static const char *g_answer;
static char g_posted[256];

HttpSearch http_find(const char *const *urls, size_t count, u32 timeout_s, size_t *found,
                     Err *err) {
    (void)timeout_s;
    int now = atomic_fetch_add(&g_asking, 1) + 1, most = atomic_load(&g_asking_most);
    while (now > most && !atomic_compare_exchange_weak(&g_asking_most, &most, now)) {
    }
    sleep_ms(1);
    HttpSearch answer = HTTP_NOT_THERE;
    for (size_t i = 0; i < count && answer == HTTP_NOT_THERE; i++) {
        atomic_fetch_add(&g_asked, 1);
        if (str_eq(urls[i], g_failing)) answer = HTTP_NO_ANSWER;
        for (const char *const *u = g_online; u && *u; u++)
            if (str_eq(*u, urls[i])) answer = HTTP_FOUND;
        *found = i;
    }
    if (answer == HTTP_NO_ANSWER) fail(err, "no connection");
    atomic_fetch_sub(&g_asking, 1);
    return answer;
}
bool http_download(const char *url, const char *dest, u32 timeout_s, Sha256 *hash, Err *err) {
    (void)url;
    (void)timeout_s;
    CHECK(!hash);
    return write_text(dest, "zip", err);
}
char *http_post_json(Arena *a, const HttpRequest *r, Err *err) {
    (void)err;
    CHECK(str_starts(r->text, "https://proart-record.azurewebsites.net/") && r->header_count == 1
          && str_eq(r->headers[0].name, "x-functions-key"));
    snprintf(g_posted, sizeof g_posted, "%s %s", r->headers[0].value, r->body);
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
    failures++;
    printf("%s:%d: report %d is not what the light bar expects\n", __FILE__, line, (int)i);
}

static void test_lightbar_commands(Arena *a) {
    Hid bars[LIGHTBAR_MAX];
    g_usb.present = 1;
    CHECK(lightbar_find(bars) == 1 && g_usb.wanted.vid == 0x0B05 && g_usb.wanted.pid == 0x1AC8
          && g_usb.wanted.min_output_len == 65);
    LightbarZones z = lightbar_default_zones();
    z.front_on = z.rgb_on = true;
    z.glow = GLOW_RAINBOW;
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
        int glow;
    } WORDS[] = {{" Breathing", 2}, {"STROBE", 3}, {"color-cycle", 4}, {"rain", 0}, {"", 0}};
    for (size_t i = 0; i < COUNT(WORDS); i++) {
        Glow e = 0;
        CHECK(glow_parse(WORDS[i].text, &e) == (WORDS[i].glow != 0) && (int)e == WORDS[i].glow);
    }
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
    bool right = true;
    for (size_t t = 0; t < COUNT(TURNS); t++) {
        for (int buttons = 0; buttons < 65536; buttons++) {
            u8 center = (u8)buttons, keys = (u8)(buttons >> 8);
            DialAction actions[DIAL_MAX_ACTIONS], same[DIAL_MAX_ACTIONS];
            u8 report[] = {0x0B, center, (u8)TURNS[t], (u8)((u16)TURNS[t] >> 8), keys};
            size_t n = dial_parse_report(report, sizeof report, actions);
            right &= (int)n == bits_in(center & 0x1F) + (TURNS[t] != 0) + bits_in(keys & 0x1E);
            for (size_t i = 0; i < n; i++)
                right &= actions[i] <= DIAL_SHORTCUT_2;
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
    static const struct {
        Ddc wire;
        bool ok;
        int writes;
    } CASES[] = {
        {{.owner = {0x0100, 0x0101}}, true, 1},
        {{.owner = {0x0001, 0x0101}}, true, 0},
        {{.owner = {0x0100, 0x0100}}, true, 0},
        {{.is_dead = true}, false, 0},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        Ddc wire = CASES[i].wire;
        Monitor m;
        monitor_open(&m, &(Display){.ddc = &wire, .id = "fake"});
        m.no_pauses = true;
        CHECK(monitor_claim_dial(&m) == CASES[i].ok && wire.writes == CASES[i].writes);
        monitor_close(&m);
    }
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

// ---- firmware

static bool is_newer(Firmware a, Firmware b) {
    return a.version != b.version ? a.version > b.version : a.calibration > b.calibration;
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
    FirmwareCheck c;
    Err err = {0};
    CHECK(firmware_check(a, MODEL, installed, &c, &err));
    CHECK(c.up_to_date && !c.url && c.installed.version == 3 && atomic_load(&g_asked) == 240);
    CHECK(atomic_load(&g_asking_most) > 1 && atomic_load(&g_asking_most) <= 6);
    CHECK_TEXT(
        json_text(a, firmware_json(a, &c), false),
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
        CHECK(firmware_check(a, MODEL, installed, &c, &err));
        CHECK(!c.up_to_date && c.newest.version == 106 && c.newest.calibration == 8
              && str_eq(c.url, online[1]));
    }
    // Without a second controller only plain files count.
    CHECK(firmware_check(a, MODEL, (Firmware){.version = 3}, &c, &err));
    CHECK(c.newest.version == 106 && !c.newest.calibration && str_eq(c.url, online[2]));
    CHECK_TEXT(json_text(a, firmware_json(a, &c), false),
               str_fmt(a,
                       "{\"model\":\"PA32UCXR\",\"current_fw\":3,\"current_fw_label\":\"MCE003\","
                       "\"current_mcu\":null,\"latest_fw\":106,\"latest_mcu\":null,"
                       "\"download_url\":\"%s\",\"up_to_date\":false}",
                       online[2]));
    // A file nobody could ask for may be newer. A newer one that was found still counts.
    g_online = NULL;
    g_failing = online[1];
    CHECK(!firmware_check(a, MODEL, installed, &c, &err) && str_eq(err.msg, "no connection"));
    g_failing = firmware_url(a, MODEL, (Firmware){4, 0});
    g_online = online;
    CHECK(firmware_check(a, MODEL, installed, &c, &err) && c.newest.version == 106);
    g_online = NULL;
    g_failing = NULL;
}

static void test_firmware_labels(void) {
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
    CHECK(is_about(gamut_coverage(corner, moved), 0.25));
    CHECK(is_about(gamut_coverage(corner, star),
                   0.4 * (1 - 1 / 25.0 - 2 / 28.0))); // each corner is cut off by another side
    CHECK(gamut_coverage(corner, far_away) == 0 && gamut_coverage(line, corner) == 0
          && gamut_coverage(corner, broken) == 0);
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

int main(void) {
    Arena a = {0};
    const char *home = use_private_home(&a);
    set_variable("ASUS_PROART_REPORT_KEY", NULL);
    test_white_light();
    test_lightbar_commands(&a);
    test_dial_reports();
    test_dial_actions();
    test_dial(&a);
    test_dial_owner();
    test_firmware_candidates(&a);
    test_firmware_check(&a);
    test_firmware_labels();
    test_firmware_download(&a);
    test_gamut();
    test_color_report(&a);
    test_loose_color_report(&a);
    test_hostile_color_report(&a);
    test_color_bars(&a);
    test_color_fetch(&a);
    remove_folder(&a, home);
    arena_release(&a);
    return failures != 0;
}
