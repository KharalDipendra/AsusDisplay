// The monitor core on stand-in monitors: a table of values for each, and a log of what was read and
// written.
#include "check.h"
#include "monitor/codes.h"
#include "monitor/finder.h"
#include "monitor/snapshot.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/config.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include "base/utf16.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#endif

static u16 random_value(void) { // often one of those that mean something to the driver
    static const u16 SPECIAL[] = {0,     1,     0x10,   0x11,   100,    0xFE,   0xFF,
                                  0x100, 0x1FE, 0x11FF, 0x12FF, 0xFE00, 0xFEFE, 0xFFFF};
    return random_below(2) ? SPECIAL[random_below(COUNT(SPECIAL))] : (u16)random_below(0x10000);
}

// ---- stand-in monitors

typedef struct {
    u8 code;
    u16 value;
} Write;
struct Ddc {
    bool has[256];
    Vcp values[256];
    const char *caps; // NULL when the monitor does not answer
    int caps_reads;
    bool takes_new_codes; // writes to codes it does not have succeed
    bool ignores_writes;  // every write fails
    bool is_silent;       // and no read is answered
    bool closed;
    u8 reads[256];
    Write writes[64];
    size_t read_count, write_count;
};

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    if (d->read_count < COUNT(d->reads)) d->reads[d->read_count++] = code;
    *out = d->values[code];
    if (d->is_silent) return fail(err, "no answer to 0x%02X", code);
    return d->has[code] || fail(err, "0x%02X unsupported", code);
}
bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    if (d->write_count < COUNT(d->writes)) d->writes[d->write_count++] = (Write){code, value};
    if (d->ignores_writes || d->is_silent) return fail(err, "no answer to 0x%02X", code);
    if (!d->has[code] && !d->takes_new_codes) return fail(err, "0x%02X unsupported", code);
    d->has[code] = true;
    d->values[code].current = value;
    return true;
}
char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    d->caps_reads++;
    if (d->caps) return str_dup(a, d->caps);
    fail(err, "no capabilities");
    return NULL;
}
bool ddc_is_silent(const Ddc *d) {
    return d->is_silent;
}
void ddc_set_sleep_multiplier(Ddc *d, double multiplier) {
    (void)d, (void)multiplier;
}
void ddc_close(Ddc *d) {
    d->closed = true;
}

static Display g_displays[8];
static size_t g_display_count;
Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    (void)a;
    (void)options;
    *count = g_display_count;
    return g_displays;
}

static void set_value(Ddc *d, u8 code, u16 current, u16 max) {
    d->has[code] = true;
    d->values[code] = (Vcp){current, max};
}
// "10=40/100 DC=5/0x20A": codes in hex, each with its value and maximum.
static void set_values(Ddc *d, const char *list) {
    for (char *p = (char *)list; *p; p += strspn(p, " ")) {
        u8 code = (u8)strtoul(p, &p, 16);
        u16 current = (u16)strtoul(p + 1, &p, 0), max = (u16)strtoul(p + 1, &p, 0);
        set_value(d, code, current, max);
    }
}
static Edid edid_of(const char *maker, const char *name) {
    Edid e = {.has_name = true};
    copy_text(e.manufacturer, sizeof e.manufacturer, maker);
    copy_text(e.name, sizeof e.name, name);
    return e;
}

// Most tests look at one monitor at a time.
static Ddc g_ddc;
static Monitor g_monitor;

static Monitor *plug_by(const char *maker, const char *name, const char *caps, const char *values) {
    if (g_monitor.id) monitor_close(&g_monitor);
    g_ddc = (Ddc){.caps = caps};
    set_values(&g_ddc, values);
    monitor_open(
        &g_monitor,
        &(Display){.ddc = &g_ddc, .id = "fake", .has_edid = true, .edid = edid_of(maker, name)});
    g_monitor.no_pauses = true;
    return &g_monitor;
}
static Monitor *plug(const char *name, const char *caps, const char *values) {
    return plug_by("AUS", name, caps, values);
}
static void forget_log(void) {
    g_ddc.read_count = g_ddc.write_count = 0;
}

// The writes since the last look, as "DC=7 E3=0x1100".
#define CHECK_WRITES(want) check_writes(__LINE__, "", want)
static void check_writes(int line, const char *what, const char *want) {
    Arena t = {0};
    Buf got = {.arena = &t}, wanted = {.arena = &t};
    for (size_t i = 0; i < g_ddc.write_count; i++)
        buf_fmt(&got, "%02X=%u ", g_ddc.writes[i].code, g_ddc.writes[i].value);
    for (char *p = (char *)want; *p; p += strspn(p, " ")) {
        u32 code = (u32)strtoul(p, &p, 16);
        buf_fmt(&wanted, "%02X=%lu ", code, strtoul(p + 1, &p, 0));
    }
    check_text_case(__FILE__, line, buf_str(&got), buf_str(&wanted), what);
    arena_release(&t);
    forget_log();
}

// ---- settings by name

static const Setting *setting(const char *key) {
    return monitor_setting(&g_monitor, setting_by_key(key));
}
// Always from the monitor.
static Reading read_setting(int line, const char *key) {
    Reading r = {0};
    Err err;
    const Setting *s = setting(key);
    monitor_new_round(&g_monitor);
    if (!s)
        check_text_case(__FILE__, line, key, NULL, "no such setting");
    else if (!monitor_read(&g_monitor, s, &r, &err))
        check_text_case(__FILE__, line, err.msg, NULL, key);
    return r;
}
#define READ(key) read_setting(__LINE__, key)
#define CHECK_SHOWN(key, want) check_shown(__LINE__, key, want)
static void check_shown(int line, const char *key, const char *want) {
    char text[READING_TEXT];
    Reading r = read_setting(line, key);
    reading_text(setting(key), &r, text);
    check_text_case(__FILE__, line, text, want, key);
}

static bool write_setting(const char *key, const char *input, bool force, Err *err) {
    const Setting *s = setting(key);
    Edit edit;
    if (!s) return fail(err, "no such setting");
    return edit_parse(s, input, force, &edit, err) && monitor_edit(&g_monitor, edit, NULL, err);
}
#define SET(key, input) set_setting(__LINE__, key, input)
static void set_setting(int line, const char *key, const char *input) {
    Err err;
    if (!write_setting(key, input, false, &err))
        check_text_case(__FILE__, line, err.msg, NULL, key);
}
// The write must fail with this error, before anything reached the monitor.
#define CHECK_REFUSED(key, input, want) check_refused(__LINE__, key, input, want)
static void check_refused(int line, const char *key, const char *input, const char *want) {
    Err err = {"it was written"};
    size_t before = g_ddc.write_count;
    if (write_setting(key, input, false, &err))
        copy_text(err.msg, sizeof err.msg, "it was written");
    check_text_case(__FILE__, line, err.msg, want, key);
    check(__FILE__, line, g_ddc.write_count == before, "nothing was sent");
}

#define NOT_LISTED(model, choice, key) \
    model " doesn't list " choice " as a value for " key ". Use --force to send it anyway."

static bool offers(const char *key) {
    return monitor_supported(&g_monitor, setting_by_key(key));
}
#define CHECK_OFFERS(keys) check_offers(__LINE__, keys, true)
#define CHECK_HIDES(keys) check_offers(__LINE__, keys, false)
static void check_offers(int line, const char *keys, bool wanted) {
    Arena t = {0};
    StrList list = str_split(&t, keys, ' ');
    for (size_t i = 0; i < list.len; i++) {
        check(__FILE__, line, offers(list.at[i]) == wanted,
              str_fmt(&t, "%s is %s", list.at[i], wanted ? "offered" : "hidden"));
    }
    arena_release(&t);
}

// ---- a current gaming monitor

// An XG27AQDMES (firmware 103), as probed: Racing mode in Wide Gamut, ELMB off, not muted, the menu
// at 30 seconds and 20 %.
static const char OLED_CAPS[] =
    "(model(XG27AQDMES)vcp(02 04 08 10 12 14(03 04 05 06 07 08 09 0B) 16 18 1A 52 59 5A 5B 5C 5D 5E 5F(0001) 60(0F 11 12) "
    "61(01 02) 62 72(5000 6400 7800 8C00 A000) 87(00 0A 14 1E 28 32 3C 46 50 5A 64) 8A 8D(01 02) C0 "
    "CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A) D6(01 05) DC(0000 0100 0200 01 02 04 05 06 07 08 09 0A) E1(00 01) "
    "E2(0000 0100 00 01 02 03) E3(00 07 08 09 0A 0B 0C 0D 0E 0F) E4(00 01 02 03 04 05) E5(00 01 02 03 04) E6 E7(00 01) "
    "E8(01 02 03 04 05 06 07 08) E9 EA(00 01 02) EB(00 01 02 03 04 05 06 07) EC(01 FF) ED(0500 0A00 0F00 00 01 02 03 FF) "
    "EE EF F0(00 01) F8(00 02 04 08) F9(00 01 02 03) FA(00 01 02 03) FB(0100 01) FC(089F) FD(787D) FF)mccs_ver(2.17))";
static Monitor *plug_oled(void) {
    return plug("XG27AQDMES", OLED_CAPS,
                "10=40/100 8D=2/2 DC=5/0x20A E9=0x141E/0x6478 ED=0x0F00/0xFFF EE=0/0 EF=0xB1/0x217 "
                "FC=0x810/0x81F FD=0x7829/0x787D FF=0x30/103");
}

static void test_reading(void) {
    static const struct {
        const char *key, *text;
    } SHOWN[] = {
        {"brightness", "40 / 100"},
        {"mode", "Racing"},
        {"color-space", "Wide Gamut"},
        {"elmb", "Off"},
        {"mute", "Off"},
        {"power-indicator", "off"},
        {"power-key-lock", "off"},
        {"key-lock", "off"},
        {"auto-input", "on"},
        {"vrr", "on"},
        {"osd-timeout", "30 / 120"},
        {"osd-transparency", "20 / 100"},
        {"proximity-distance", "Off"},
        {"proximity-timer", "turn on the detection distance first"},
        {"vcp-version", "2.23 (new)"},
        {"firmware", "103 (MCM103, panel 48)"},
    };
    plug_oled();
    for (size_t i = 0; i < COUNT(SHOWN); i++)
        CHECK_SHOWN(SHOWN[i].key, SHOWN[i].text);
    CHECK(READ("proximity-timer").lock && !READ("proximity-distance").lock);
    CHECK_TEXT(choice_with_value(setting("mode"), READ("mode").value)->name, "racing");
    CHECK(READ("auto-input").value == 1 && READ("key-lock").value == 0);

    set_value(&g_ddc, 0xDC, 0x0105, 0x20A);
    CHECK_SHOWN("color-space", "sRGB");
    CHECK_SHOWN("mode", "Racing");
    set_value(&g_ddc, 0xDC, 0x0305, 0x20A);
    CHECK_SHOWN("color-space", "unknown (0x0305)");
    set_value(&g_ddc, 0xED, 0x0502, 0xFFF);
    CHECK_SHOWN("proximity-distance", "Up to 90 cm");
    CHECK_SHOWN("proximity-timer", "5 minutes");
    set_value(&g_ddc, 0xE9, 0xFE1E, 0x6478); // only the byte that says "not now" is locked
    CHECK(!READ("osd-timeout").lock && READ("osd-transparency").lock);

    Err err;
    Reading r;
    CHECK(!monitor_read(&g_monitor, setting("reset"), &r, &err));
    CHECK_TEXT(err.msg, "reset is write-only");
    CHECK(!monitor_read(&g_monitor, setting("volume"), &r, &err));
    CHECK_TEXT(err.msg, "0x62 unsupported");
    CHECK(setting("Brightness") && !setting("bright"));
}

static void test_information(void) {
    static const struct {
        const char *key;
        u8 code;
        u16 current;
        const char *text;
    } CASES[] = {
        {"orientation", 0xAA, 1, "0°"},
        {"orientation", 0xAA, 0xF1, "0°"},
        {"orientation", 0xAA, 2, "90°"},
        {"orientation", 0xAA, 3, "180°"},
        {"orientation", 0xAA, 0xF2, "180°"},
        {"orientation", 0xAA, 0xF0, "270°"},
        {"orientation", 0xAA, 9, "0x09"},
        {"battery", VCP_BATTERY, 80, "80%"},
        {"mcu-firmware", VCP_MCU_FIRMWARE, 12, "12"},
        {"mcu-firmware", VCP_MCU_FIRMWARE, 0xFE, "none"},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        plug("MB16AHG", NULL, "EF=0xB1/0x217");
        set_value(&g_ddc, CASES[i].code, CASES[i].current, 0);
        CHECK_SHOWN(CASES[i].key, CASES[i].text);
    }

    static const struct {
        const char *model;
        u16 current, calibration;
    } MCU[] = {
        {"PA32UCXR", 12, 12},
        {"PA32UCXR", 0, 0},
        {"PA32UCXR", VCP_NOT_NOW, 0},
        {"MB16AHG", 12, 0},
    };
    Firmware firmware;
    for (size_t i = 0; i < COUNT(MCU); i++) {
        plug(MCU[i].model, NULL, "EF=0xB1/0x217 FF=0x30/103");
        CHECK(monitor_firmware(&g_monitor, &firmware, NULL) && !firmware.calibration);
        set_value(&g_ddc, VCP_MCU_FIRMWARE, MCU[i].current, 0);
        CHECK(monitor_firmware(&g_monitor, &firmware, NULL) && firmware.version == 103
              && firmware.calibration == MCU[i].calibration);
    }
    Err err;
    plug("MB16AHG", NULL, "");
    CHECK(!monitor_firmware(&g_monitor, &firmware, &err));
    CHECK_TEXT(err.msg, "couldn't read firmware version from MB16AHG");
}

// The vendor byte and table version stay the same as long as the monitor is connected.
static void test_version_is_read_once(void) {
    plug_oled();
    CHECK_SHOWN("vcp-version", "2.23 (new)");
    forget_log();
    CHECK_SHOWN("vcp-version", "2.23 (new)");
    CHECK(!g_ddc.read_count);
}

// Several settings share a code: a write must leave the other ones alone.
static void test_shared_codes(void) {
    static const struct {
        const char *key, *input, *writes;
    } STEPS[] = {
        {"mode", "fps", "DC=7"},
        {"color-space", "dci-p3", "DC=0x207"},
        {"mode", "racing", "DC=0x205"},
        {"color-space", "wide-gamut", "DC=5"},
        {"proximity-distance", "90cm", "ED=0x0F02"},
        {"proximity-timer", "5min", "ED=0x0502"},
        {"proximity-distance", "off", "ED=0x0500"},
        {"osd-timeout", "20", "E9=0x1414"},
        {"osd-transparency", "60", "E9=0x3C14"},
        {"osd-timeout", "+10", "E9=0x3C1E"},
        {"osd-timeout", "+999999999999", "E9=0x3C78"},
        {"osd-transparency", "-9999999999", "E9=0x0078"},
        {"power-indicator", "on", "FC=0x811"},
        {"key-lock", "toggle", "FC=0x815"},
        {"key-lock", "off", "FC=0x811"},
        {"auto-input", "0", "FC=0x801"},
        {"mute", "on", "8D=1"},
        {"elmb", "on", "EE=1"},
    };
    plug_oled();
    for (size_t i = 0; i < COUNT(STEPS); i++) {
        SET(STEPS[i].key, STEPS[i].input);
        check_writes(__LINE__, STEPS[i].key, STEPS[i].writes);
    }
    CHECK_REFUSED("osd-timeout", "121", "osd-timeout goes from 0 to 120");
}

static void test_sliders(void) {
    static const struct {
        const char *input;
        int written;
    } INPUTS[] = {
        // from 50 of 100; -1 is refused
        {"40", 40},
        {" 40 ", 40},
        {"0x1F", 31},
        {"+5", 55},
        {"-5", 45},
        {"+0x10", 66},
        {"100", 100},
        {"101", -1},
        {"0x-5", -1},
        {"--5", -1},
        {"+999999999999999999", 100},
        {"-999999999999999999", 0},
        {"half", -1},
        {"", -1},
        {"+", -1},
        {"5%", -1},
    };
    for (size_t i = 0; i < COUNT(INPUTS); i++) {
        plug("XG27ACDMS", "(vcp(10 90 EF))", "10=50/100 90=50/0 EF=0xB1/0x217");
        bool ok = write_setting("brightness", INPUTS[i].input, false, NULL);
        CHECK_CASE(ok == (INPUTS[i].written >= 0) && g_ddc.write_count == ok, INPUTS[i].input);
        CHECK_CASE(!ok || g_ddc.writes[0].value == INPUTS[i].written, INPUTS[i].input);
    }
    CHECK_REFUSED("brightness", " 5% ", "brightness needs a number, got '5%'");
    CHECK_REFUSED("brightness", "101", "brightness goes from 0 to 100");
    SET("hue", "100"); // reports no maximum
    CHECK_REFUSED("hue", "101", "hue goes from 0 to 100");
}

// Dragging a slider must not ask for the maximum again each time, until something else may have
// changed it.
static void test_what_is_read_again(void) {
    static const struct {
        u8 code;
        u16 value;
        const char *slider;
        bool again;
    } CASES[] = {
        {0x12, 5, "brightness", false}, {0xDC, 5, "brightness", true},
        {0x04, 1, "brightness", true},  {0xEC, 1, "brightness", true},
        {0xE6, 2, "brightness", true},  {0xE6, 2, "contrast", false},
        {0x14, 11, "red", true},        {0x14, 11, "brightness", false},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        plug("XG27ACDMS", "(vcp(10 12 14 16 DC(04 05) E6 EF))",
             "10=70/100 12=5/100 16=7/100 DC=4/10 EF=0xB1/0x217");
        g_ddc.takes_new_codes = true;
        SET(CASES[i].slider, "10");
        forget_log();
        SET(CASES[i].slider, "20");
        SET(CASES[i].slider, "30");
        CHECK(!g_ddc.read_count);
        CHECK(monitor_write_code(&g_monitor, CASES[i].code, CASES[i].value, NULL, NULL));
        SET(CASES[i].slider, "40");
        CHECK_CASE(g_ddc.read_count == CASES[i].again, CASES[i].slider);
    }
}

static void test_a_round_reads_each_code_once(void) {
    plug_oled();
    set_values(&g_ddc, "14=6/11 16=50/100 18=50/100 1A=50/100");
    monitor_caps(&g_monitor, NULL);
    monitor_caps(&g_monitor, NULL);
    CHECK(g_ddc.caps_reads == 1);
    for (int round = 0; round < 2; round++) {
        monitor_new_round(&g_monitor);
        forget_log();
        for (SettingId id = 0; id < SETTING_COUNT; id++) {
            const Setting *s = monitor_supported(&g_monitor, id);
            Reading r;
            // Twice: an error is remembered as well.
            for (int i = 0; s && i < 2; i++)
                CHECK(monitor_read(&g_monitor, s, &r, NULL)
                      == (s->kind != ACTION && g_ddc.has[s->code]));
        }
        CHECK(g_ddc.read_count > 10);
        for (size_t i = 0; i < g_ddc.read_count; i++)
            CHECK(!memchr(g_ddc.reads + i + 1, g_ddc.reads[i], g_ddc.read_count - i - 1));
    }
}

// In C a text may fill its array to the last byte and then has no end.
// Each question to a monitor that is gone takes long, so a round ends after a few.
static void test_a_monitor_that_stops_answering(void) {
    Monitor *m = plug("XG27ACDMS", OLED_CAPS, "10=50/100 12=80/100 EF=177/535");
    static const u8 CODES[] = {VCP_BRIGHTNESS, VCP_CONTRAST, VCP_RED_GAIN, VCP_GREEN_GAIN,
                               VCP_BLUE_GAIN};
    Vcp unused;
    Err err;
    g_ddc.is_silent = true;
    g_ddc.read_count = 0;
    monitor_new_round(m);
    for (size_t i = 0; i < COUNT(CODES); i++)
        CHECK(!register_look(&m->registers, CODES[i], &unused, &err));
    CHECK(g_ddc.read_count == 3 && str_starts(err.msg, "no answer"));
    // Whoever wants to know now asks all the same, and one answer is enough to go on.
    g_ddc.is_silent = false;
    CHECK(monitor_read_code(m, VCP_BRIGHTNESS, &unused, NULL) && g_ddc.read_count == 4);
    CHECK(!register_look(&m->registers, VCP_BLUE_GAIN, &unused, NULL));
    monitor_new_round(m);
    CHECK(register_look(&m->registers, VCP_CONTRAST, &unused, NULL));

    // That it does not have a code is an answer.
    g_ddc.read_count = 0;
    monitor_new_round(m);
    for (size_t i = COUNT(CODES); i-- > 0;)
        register_look(&m->registers, CODES[i], &unused, NULL);
    CHECK(g_ddc.read_count == COUNT(CODES));
}

// What the rules say without a monitor has to fit what they say about one.
static void test_rules_agree(void) {
    Monitor *m = plug("XG27ACDMS", OLED_CAPS, "10=50/100 EF=177/535");
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_setting(m, id);
        if (!s || !setting_is_changeable(s)) continue;
        Effect e = rules_effect(monitor_layout(m), m->model.line, s->code, 0, s->mask);
        CHECK(e.reach < REACH_PICTURE || rules_outdates_picture(id));
        CHECK(e.reach != REACH_ITSELF || !rules_outdates_picture(id));
    }
}

static void test_texts_have_an_end(void) {
    static const char *const MODELS[] = {"PG27AQDM", "PA32UCXR", "VG27AQ1A", "MB16AHP"};
    for (size_t i = 0; i < COUNT(MODELS); i++)
        for (Layout layout = 0; layout <= LAYOUT_DISPLAYWIDGET; layout++) {
            const Setting *settings[SETTING_COUNT];
            Model model = model_from_name(MODELS[i]);
            catalog_settings(&model, layout, settings);
            for (SettingId id = 0; id < SETTING_COUNT; id++)
                for (size_t c = 0; settings[id] && c < settings[id]->choice_count; c++) {
                    const Choice *choice = &settings[id]->choices[c];
                    CHECK(memchr(choice->name, 0, sizeof choice->name));
                    CHECK(memchr(choice->label, 0, sizeof choice->label));
                }
        }
}

static void test_choices(void) {
    plug("XG27ACDMS",
         "(vcp(DC(01 02 04 05 0A) E2(0000 0100 00 01 02 03 04) E3 FB(0100 01 02 03 07) EF))",
         "DC=4/10 E2=0x101/0x104 E3=0/15 EF=0xB1/0x217 FB=0x30B/0xFE");
    CHECK_REFUSED("hdr", "off",
                  "can't switch HDR off over DDC/CI; turn off HDR in your display settings");
    CHECK_REFUSED("hdr", "hdr500", NOT_LISTED("XG27ACDMS", "hdr500", "hdr"));
    CHECK_REFUSED("hdr", "dolby-bright", NOT_LISTED("XG27ACDMS", "dolby-bright", "hdr"));
    CHECK_REFUSED("fps-counter", "graph", "XG27ACDMS does not support fps-counter");
    CHECK_REFUSED("fps-counter", "loud", "fps-counter takes one of: off, number, graph");
    CHECK_REFUSED("vrr", "on", "XG27ACDMS does not support vrr");
    CHECK_REFUSED("firmware", "1", "firmware is read-only");
    CHECK_REFUSED("reset", "reset",
                  "reset: Resets every setting of the current picture mode to factory defaults. "
                  "Use --force to do it anyway.");
    SET("hdr", "HDR400");
    CHECK_WRITES("E2=0x104");
    SET("mode", "srgb"); // this one has the second sRGB mode in place of the first
    CHECK_WRITES("DC=10");
    CHECK(write_setting("crosshair", "0x11FF", true,
                        NULL)); // only a ProArt preset is written in two steps
    CHECK_WRITES("E3=0x11FF");
    SET("osd-shortcut-1", "2"); // a plain number goes into the setting's own byte
    CHECK_WRITES("FB=0x20B");

    plug("VA24EHE", "(vcp(DC(01 02 03 04 0A) EF))", "DC=4/10 EF=0xB1/0x217");
    SET("mode", "srgb");
    CHECK_WRITES("DC=3");
}

static void test_switches_at_once(void) {
    plug_oled();
    CHECK(monitor_write_switches(&g_monitor, 0x0002, 0x4009, NULL, NULL));
    CHECK_WRITES("FD=0x3822");
    CHECK(monitor_write_switches(&g_monitor, 0x0002, 0x4009, NULL, NULL));
    CHECK(monitor_write_switches(&g_monitor, 0, 0, NULL, NULL));
    CHECK_WRITES("");
}

// A write the monitor did not take must never look like it worked.
static void test_failed_writes(void) {
    static const struct {
        const char *key, *input, *error;
    } CASES[] = {
        {"brightness", "10", "no answer to 0x10"},    {"mode", "fps", "no answer to 0xDC"},
        {"color-space", "srgb", "no answer to 0xDC"}, {"osd-timeout", "20", "no answer to 0xE9"},
        {"vrr", "off", "no answer to 0xFD"},          {"elmb", "on", "no answer to 0xEE"},
        {"volume", "10", "0x62 unsupported"},         {"key-lock", "on", "no answer to 0xFC"},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        Err err = {0};
        plug_oled();
        g_ddc.ignores_writes = true;
        CHECK(!write_setting(CASES[i].key, CASES[i].input, true, &err));
        CHECK_TEXT_CASE(err.msg, CASES[i].error, CASES[i].key);
    }
    Err err = {0};
    plug("PA32UCXR", "(vcp(E3(11) EF))", "E3=0x5FF/0xFFFF EF=0xB1/0x217");
    g_ddc.ignores_writes = true;
    CHECK(!write_setting("mode", "hdr-hlg-bt2100", false, &err));
    CHECK_WRITES("E3=0x1100"); // the second step is not tried
    CHECK_TEXT(err.msg, "no answer to 0xE3");

    static const u8 CODES[] = {0x12, 0xDC, 0xFD};
    for (size_t i = 0; i < COUNT(CODES); i++) {
        Snapshot values = {0};
        plug_oled();
        g_ddc.ignores_writes = true;
        snapshot_put(&values, CODES[i], 2);
        CHECK(snapshot_write(&g_monitor, &values, false, &err) == -1);
    }
    CHECK(!monitor_write_switches(&g_monitor, 0, 1, NULL, NULL));
    g_ddc.has[VCP_SWITCHES] = false;
    CHECK(!monitor_write_switches(&g_monitor, 0, 1, NULL, NULL));
}

// A monitor that never gave its capabilities may have any choice; it is asked, not guessed.
static void test_choices_without_capabilities(void) {
    plug("XG27ACDMS", NULL, "10=50/100 DC=4/10 E3=0/15 EF=0xB1/0x217");
    SET("mode", "fps");
    SET("crosshair", "3");
    CHECK_WRITES("DC=7 E3=3");
}

// ---- which settings a monitor has

static void test_what_is_offered(void) {
    plug_oled();
    CHECK_OFFERS(
        "mute power-indicator power-key-lock key-lock auto-input osd-timeout osd-transparency");
    CHECK_OFFERS("proximity-distance proximity-timer color-space elmb");
    CHECK_HIDES("rest-reminder"); // 0xED is the proximity sensor on this one

    plug("XG27AQ", "(vcp(10 12 DC(01 02 04 05 06 07 08) ED(00 01 02 03 04 05 06) EE(00 01) EF FF))",
         "DC=5/8 EE=0/1 EF=0xB1/0x110");
    CHECK_OFFERS("rest-reminder power-saving mode");
    CHECK_HIDES("proximity-distance color-space elmb");
    SET("mode", "fps"); // the mode has the whole code for itself
    CHECK_WRITES("DC=7");

    plug("PG49WCD", "(vcp(10 DC(03 0B) E9(00 01) EE(00 1E 28 32 3C 5A) EF FF))",
         "DC=3/32 E9=0/1 EE=0x1E/0x5A EF=0xB1/0x217");
    CHECK_HIDES("elmb osd-timeout osd-transparency");
    plug("PA32QCV", "(vcp(10 12 8D(01 02) E3 E9 EF FC(001F) FF))", "EF=0xB1/0x217 FC=0/0x1F");
    CHECK_OFFERS("mute");
    CHECK_HIDES("key-lock osd-timeout");
    plug_by("DEL", "U2720Q", "(vcp(10 DC(04) E6 EF))", "EF=2/3");
    CHECK_OFFERS("brightness");
    CHECK_HIDES("mode blue-light");
    char why[LACK_TEXT];
    lack_text(monitor_lack(&g_monitor, setting("mode")), setting("mode"), why);
    CHECK_TEXT(why, "ASUS-only setting; this isn't an ASUS monitor");
    CHECK(!g_monitor.is_asus);
}

// Some monitors carry the brand in their name.
static void test_brand_in_the_name(void) {
    static const char *const NAMES[] = {"XG27UQ", "ROG XG27UQ", "ASUS XG27UQ", "asus  XG27UQ "};
    for (size_t i = 0; i < COUNT(NAMES); i++) {
        plug(NAMES[i], "(vcp(10 DC(01 02 03 04 05 06 07 08) EF))", "DC=4/8 EF=0xB1/0x110");
        CHECK(g_monitor.model.line == LINE_GAMING);
        CHECK_TEXT(setting("mode")->label, "GameVisual");
        CHECK_SHOWN("mode", "User");
        SET("mode", "fps");
        CHECK_WRITES("DC=7");
    }
}

// Whatever the monitor says about itself, private codes stay with ASUS monitors and only listed
// switches are offered.
static void test_random_monitors(void) {
    static const char *const MODELS[] = {"XG27ACDMS", "VG27AQL1A", "PA32UCXR", "VA24EHE",
                                         "MB16AHG",   "R1_D",      "DELL27"};
    for (int round = 0; round < 1500; round++) {
        char caps[256], values[32];
        u16 switches = random_value(), vendor = random_below(5) < 3 ? 0xB1 : random_value();
        bool has_caps = random_below(5) > 0;
        snprintf(
            caps, sizeof caps,
            "(vcp(10 12 14(05 0B) 16 79 90 C0 DC(04 0A) E0 E1(00 01) E3(05) E6 E8(FE) EF F3(01) F8(00 02) FD(%04X)))",
            switches);
        snprintf(values, sizeof values, "EF=%u/%u", vendor, random_below(5) < 3 ? 0x217 : 0x100);
        plug(MODELS[random_below(COUNT(MODELS))], has_caps ? caps : NULL, values);

        for (SettingId id = 0; id < SETTING_COUNT; id++) {
            const Setting *s = monitor_setting(&g_monitor, id);
            if (!s) continue;
            Vcp v = {random_value(), random_value()};
            bool locked = reading_from(s, v).lock;
            CHECK(!locked || s->kind == SLIDER || s->kind == CHOICE);
            CHECK(!(locked && s->kind == SLIDER && !(s->flags & SHARES_CODE) && v.max > 254));
            if (!monitor_supported(&g_monitor, id)) continue;
            CHECK(rules_is_asus_vendor(vendor) || !code_is_private(s->code));
            CHECK(!(s->flags & NOT_ON_OLED && g_monitor.model.is_oled));
            CHECK(!has_caps || s->kind != SWITCH
                  || (s->code == VCP_SWITCHES && switches & s->mask));
        }
    }
}

// ---- locked settings

// 0xFE means "not in the current mode", but not everywhere: it is also a brightness, a time and a
// firmware version.
static void test_locks(void) {
    static const struct {
        const char *model, *key;
        u16 current, max;
        bool locked, legacy;
    } CASES[] = {
        {"PA32QCV", "brightness", 254, 400, false, 0},
        {"PA32QCV", "brightness", 0x1FE, 400, false, 0},
        {"PA32QCV", "brightness", 254, 254, true, 0},
        {"PA32QCV", "brightness", 50, 0, true, 0},
        {"PA32UCXR", "hue", 50, 0, false, 0},
        {"XG27ACDMS", "usage-hours", 254, 0xFFFF, false, 0},
        {"XG27ACDMS", "usage-hours", 510, 0xFFFF, false, 0},
        {"XG27ACDMS", "firmware", 0x30, 254, false, 0},
        {"PA32UCXR", "mcu-firmware", 254, 254, false, 0},
        {"R1_D", "side-view", 254, 254, true, 0},
        {"XG27ACDMS_D", "side-view", 254, 254, true, 0},
        // HDR is off while the maximum is 0, but the reminder that has its code on newer monitors
        // has no such rule.
        {"XG27ACDMS", "hdr", 0, 0, true, 0},
        {"VG27AQL1A", "hdr", 0, 0, true, 1},
        {"XG27ACDMS", "hdr", 0, 0xFE, true, 0},
        {"XG27ACDMS", "hdr", 0x101, 0xFE, false, 0},
        {"XG27ACDMS", "hdr", 0xFE, 0x104, true, 0},
        {"XG27ACDMS", "pixel-clean-reminder", 0, 0, false, 0},
        {"XG27ACDMS", "pixel-clean-reminder", 8, 0xFE, false, 0},
        {"XG27ACDMS", "pixel-clean-reminder", 0xFE, 0xFE, true, 0},
        // The maximum of a mode or an input says nothing.
        {"PA32QCV", "mode", 0x16FF, 0xFE, false, 0},
        {"XG27ACDMS", "mode", 4, 0xFE, false, 0},
        {"PA32QCV", "input", 0x0F, 0xFE, false, 0},
        {"PA32QCV", "language", 2, 0xFE, false, 0},
        {"PA32QCV", "power", 1, 0xFE, false, 0},
        {"PA32QCV", "rest-reminder", 6, 0xFE, false, 0},
        {"XG27ACDMS", "screen-move", 3, 0xFE, false, 0},
        {"PA32QCV", "mode", 0xFE, 0xFE, true, 0},
        {"XG27ACDMS", "mode", 0xFE, 0xFE, true, 0},
        {"PA32QCV", "input", 0xFE, 0xFE, true, 0},
        {"PA32QCV", "language", 0xFE, 0xFE, true, 0},
        {"PA32QCV", "power", 0xFE, 0xFE, true, 0},
        {"PA32QCV", "rest-reminder", 0xFE, 0xFE, true, 0},
        {"XG27ACDMS", "screen-move", 0xFE, 0xFE, true, 0},
        {"XG27ACDMS", "gamma", 0x7800, 0x96, false, 0},
        {"XG27ACDMS", "gamma", 0x7800, 0xFE, false, 0},
        {"XG27ACDMS", "gamma", 0x7800, 0, true, 0},
        {"XG27ACDMS", "gamma", 0xFE, 0xFE, true, 0},
        {"XG27ACDMS", "gamma", 0xFE00, 0xA000, true, 0},
        {"XG27ACDMS", "gamma", 0x7800, 0xFE00, true, 0},
        // Two settings in one code: each looks at its own byte.
        {"PA32QCV", "osd-shortcut-1", 0x3FE, 0xFE, false, 0},
        {"PA32QCV", "osd-shortcut-2", 0x3FE, 0xFE, true, 0},
        {"PA32QCV", "osd-shortcut-1", 0xFE0B, 0xFE, true, 0},
        {"PA32QCV", "osd-shortcut-2", 0xFE0B, 0xFE, false, 0},
        {"PA32QCV", "osd-shortcut-1", 0xFEFE, 0xFEFE, true, 0},
        {"PA32QCV", "osd-shortcut-2", 0xFEFE, 0xFEFE, true, 0},
        {"XG27ACDMS", "pip-source-a", 0xFE, 0xFE, true, 0},
        {"XG27ACDMS", "pip-source-b", 0xFE, 0xFE, true, 0},
        {"XG27ACDMS", "pip-mode-a", 0xFE, 0xFE, true, 0},
        {"XG27ACDMS", "pip-mode-b", 0xFE, 0xFE, true, 0},
    };
    static const struct {
        const char *model, *key;
        u16 current;
    } NEVER_BY_MAXIMUM[] = {
        {"PA32QCV", "osd-shortcut-1", 0x30B}, {"PA32QCV", "osd-shortcut-2", 0x30B},
        {"XG27ACDMS", "pip-source-a", 0xF11}, {"XG27ACDMS", "pip-source-b", 0xF11},
        {"XG27ACDMS", "pip-mode-a", 0x405},   {"XG27ACDMS", "pip-mode-b", 0x405},
    };
    static const u16 MAXIMA[] = {0xFE, 0xFE00, 0xFEFE, 0xFFFF, 0};
    for (size_t i = 0; i < COUNT(CASES); i++) {
        plug(CASES[i].model, NULL, CASES[i].legacy ? "EF=0xB1/0x110" : "EF=0xB1/0x217");
        const Setting *s = setting(CASES[i].key);
        Vcp raw = {CASES[i].current, CASES[i].max};
        if (!s)
            CHECK_TEXT_CASE("no such setting", CASES[i].key, CASES[i].model);
        else
            CHECK_CASE(!reading_from(s, raw).lock == !CASES[i].locked, CASES[i].key);
    }
    for (size_t i = 0; i < COUNT(NEVER_BY_MAXIMUM); i++) {
        plug(NEVER_BY_MAXIMUM[i].model, NULL, "EF=0xB1/0x217");
        for (size_t k = 0; k < COUNT(MAXIMA); k++) {
            Vcp raw = {NEVER_BY_MAXIMUM[i].current, MAXIMA[k]};
            CHECK_CASE(!reading_from(setting(NEVER_BY_MAXIMUM[i].key), raw).lock,
                       NEVER_BY_MAXIMUM[i].key);
        }
    }
}

// The gains only work in the User colour temperature, except on ProArt monitors.
static void test_gains(void) {
    plug("XG27ACDMS", "(vcp(14(05 0B) 16 EF))", "14=5/11 16=50/100 EF=0xB1/0x217");
    CHECK(READ("red").lock);
    CHECK_SHOWN("red", "set Color Temperature to User");
    set_value(&g_ddc, 0x14, 0x0B, 0x0B);
    CHECK_SHOWN("red", "50 / 100");
    plug("PA32UCXR", "(vcp(14(05) 16 EF))", "14=5/11 16=50/100 EF=0xB1/0x217");
    CHECK(!READ("red").lock);
}

// ---- ProArt and docks

static void test_proart(void) {
    plug("PA32UCXR", "(vcp(E3(05 11 12) EF))", "E3=0x5FF/0xFFFF EF=0xB1/0x217");
    SET("mode", "srgb");
    CHECK_WRITES("E3=0x5FF");
    SET("mode", "hdr-hlg-bt2100"); // the monitor needs the group first
    CHECK_WRITES("E3=0x1100 E3=0x11FF");
    SET("mode", "hdr-hlg-dci");
    CHECK_WRITES("E3=0x1200 E3=0x12FF");
    CHECK_REFUSED("mode", "dicom", NOT_LISTED("PA32UCXR", "dicom", "mode"));

    plug("PA32QCV", "(vcp(10(0A 15E) AA C0 E3(01 05 16) EF FB(01 02 03 04 08 09 0A 0B 0C 0E)))",
         "10=200/400 AA=0x1F3/4 C0=4736/0 E3=0x16FF/0xFE EF=0xB1/0x217 FB=0x30B/0xFE");
    CHECK_SHOWN("brightness", "209 nits (step 200 / 400)");
    CHECK_SHOWN("usage-hours", "78h 56m"); // this model counts minutes
    CHECK_SHOWN("orientation", "90°");
    CHECK_SHOWN("osd-shortcut-1", "Brightness");
    CHECK_SHOWN("osd-shortcut-2", "Volume");
    CHECK(write_setting("osd-shortcut-2", "input", true, NULL));
    SET("osd-shortcut-1", "10");
    CHECK_WRITES("FB=0x307 FB=0xA07");

    plug("XG27ACDMS", "(vcp(C0 EF))", "C0=2075/0 EF=0xB1/0x217");
    CHECK_SHOWN("usage-hours", "2075 hours");
    plug("AirVision_D", "(vcp(10 EF))", "10=4/9 EF=0xB1/0x217");
    CHECK_SHOWN("brightness", "5 / 10");
}

// ---- undo, compare and profiles

// Values by code, or -1 for one that is not in the set.
static int saved_value(const Snapshot *s, u8 code) {
    return codes_have(&s->has, code) ? s->value[code] : -1;
}
static Snapshot take(SnapshotPurpose purpose) {
    Snapshot s;
    monitor_new_round(&g_monitor);
    CHECK(snapshot_take(&g_monitor, purpose, &s, NULL));
    return s;
}

static void test_undo(void) {
    Monitor *m = plug_oled();
    set_value(&g_ddc, 0xDC, 0x0105, 0x20A);
    Snapshot undo = take(FOR_UNDO), profile = take(FOR_PROFILE);
    CHECK(saved_value(&undo, 0xDC) == 0x0105 && saved_value(&undo, 0xEE) == 0
          && saved_value(&undo, 0x10) == 40);
    static const u8 NOT_PICTURE[] = {
        0x8D, 0xE9, 0xED, 0xFC}; // undo must never lock the joystick again or change the menu
    for (size_t i = 0; i < COUNT(NOT_PICTURE); i++)
        CHECK(!codes_have(&undo.has, NOT_PICTURE[i]));
    CHECK(saved_value(&profile, 0xFC) == -1 && saved_value(&profile, 0xE9) == 0x141E
          && saved_value(&profile, 0x10) == 40);

    SET("mode", "fps");
    SET("color-space", "dci-p3");
    SET("elmb", "on");
    CHECK(snapshot_write(m, &undo, true, NULL) > 0);
    CHECK(g_ddc.values[0xDC].current == 0x0105 && g_ddc.values[0xEE].current == 0);

    // 0xFD: three settings this monitor has, pixel cleaning (0x10), and a bit nobody knows (0x80).
    m = plug("XG27ACDMS", "(vcp(10 60(0F 11) 62 FD(0039) EF))",
             "10=50/100 60=15/18 62=40/100 FD=0xA9/0xFF EF=0xB1/0x217");
    undo = take(FOR_UNDO);
    CHECK(codes_count(&undo.has) == 2 && saved_value(&undo, 0x10) == 50
          && saved_value(&undo, 0xFD) == 0xA9);
    monitor_write_code(m, 0x10, 80, NULL, NULL);
    monitor_write_code(m, 0xFD, 0x80, NULL, NULL);
    CHECK(snapshot_write(m, &undo, true, NULL) == 2);
    CHECK(g_ddc.values[0x10].current == 50 && g_ddc.values[0xFD].current == 0xA9);
    forget_log();
    monitor_new_round(m);
    CHECK(snapshot_write(m, &undo, true, NULL) == 0);
    CHECK_WRITES("");
    // The monitor's own buttons.
    g_ddc.values[0x10].current = 20;
    monitor_new_round(m);
    CHECK(snapshot_write(m, &undo, true, NULL) == 1 && g_ddc.values[0x10].current == 50);

    // One of the two settings in 0xFB is locked, so the code as a whole cannot be put back.
    m = plug("PA32QCV", "(vcp(10 EF FB(03 0B)))", "10=200/400 FB=0x3FE/0xFE EF=0xB1/0x217");
    undo = take(FOR_UNDO);
    CHECK(codes_count(&undo.has) == 1 && saved_value(&undo, 0x10) == 200);
}

// A profile also takes the basic values of a monitor that does not list them.
static void test_basic_values(void) {
    plug("XG27ACDMS", "(vcp(10 EF))", "10=50/100 12=80/100 14=0xFE/0xFE DC=4/10 EF=0xB1/0x217");
    Snapshot s = take(FOR_PROFILE);
    CHECK(codes_count(&s.has) == 3 && saved_value(&s, 0x12) == 80 && saved_value(&s, 0xDC) == 4);
    plug_by("DEL", "U2720Q", "(vcp(10))", "10=50/100 DC=4/10");
    s = take(FOR_PROFILE);
    CHECK(codes_count(&s.has) == 1);
    Err err;
    plug_by("DEL", "U2720Q", "(vcp(10))", "");
    CHECK(!snapshot_take(&g_monitor, FOR_UNDO, &s, &err));
    CHECK_TEXT(err.msg, "0x10 unsupported");
}

// Of the first or last write of a code; the number of writes when there is none.
static size_t position(u8 code, bool last) {
    size_t found = g_ddc.write_count;
    for (size_t i = 0; i < g_ddc.write_count; i++) {
        if (g_ddc.writes[i].code != code) continue;
        found = i;
        if (!last) break;
    }
    return found;
}
// Any set of values: the mode goes first, colour temperature before the gains, blue light before
// what it moves, nothing twice, and nothing dangerous.
static void test_random_batches(void) {
    static const u8 NEVER[] = {0x04, 0x05, 0x06, 0x08, 0x0A, 0xD6, 0xE2, 0xE8, 0xEB, 0xEC};
    static const u8 GAINS[] = {0x16, 0x18, 0x1A}, AGAIN[] = {0x10, 0x1A};
    static const u8 OTHERS[] = {0x10, 0x12, 0x14, 0x16, 0x18, 0x1A, 0xDC, 0xE3, 0xE6, 0xF8, 0xFD};
    for (int round = 0; round < 1000; round++) {
        bool proart = random_below(3) == 0, legacy = !proart && random_below(4) == 0;
        u8 mode = proart ? 0xE3 : 0xDC;
        Monitor *m = plug(proart ? "PA32UCXR" : "XG27ACDMS", OLED_CAPS,
                          legacy ? "EF=0xB1/0x100" : "EF=0xB1/0x217");
        set_values(
            &g_ddc,
            "10=50/100 12=50/100 14=5/11 16=50/100 18=50/100 1A=50/100 DC=9/10 E3=0x1FF/0xFFFF E6=0/4 "
            "FD=0x7879/0x7879");
        g_ddc.takes_new_codes = true;
        Snapshot set = {0};
        for (size_t i = 0; i < COUNT(NEVER); i++)
            if (random_below(3)) snapshot_put(&set, NEVER[i], random_value());
        for (size_t i = 0; i < COUNT(OTHERS); i++)
            if (random_below(3)) snapshot_put(&set, OTHERS[i], random_value());
        bool skip_unchanged = random_below(2);
        int written = snapshot_write(m, &set, skip_unchanged, NULL);

        size_t count = g_ddc.write_count, first_mode = position(mode, false),
               blue_light = position(0xE6, true);
        // An HLG preset takes two writes.
        bool in_two_steps = count > 1 && g_ddc.writes[0].code == g_ddc.writes[1].code;
        CHECK(written >= 0 && (size_t)written + in_two_steps == count
              && (first_mode == 0 || first_mode == count));
        for (size_t i = 0; i < count; i++) {
            Write w = g_ddc.writes[i];
            CHECK(!memchr(NEVER, w.code, sizeof NEVER) && !(legacy && w.code == VCP_LEGACY_HDR));
            CHECK(!(w.code == 0xFD && w.value & PIXEL_CLEANING_BIT));
        }
        for (size_t i = 0; i < COUNT(OTHERS) && !skip_unchanged; i++) {
            u8 code = OTHERS[i];
            bool wanted = codes_have(&set.has, code) && code != 0xFD
                          && !(legacy && code == VCP_LEGACY_HDR);
            CHECK(!wanted || position(code, false) < count);
        }
        size_t temperature = position(0x14, false);
        for (size_t i = 0; i < COUNT(GAINS); i++)
            CHECK(temperature == count || temperature <= position(GAINS[i], false));
        for (size_t i = 0; i < COUNT(AGAIN) && blue_light < count; i++) {
            size_t last = position(AGAIN[i], true);
            CHECK(!codes_have(&set.has, AGAIN[i]) || (last > blue_light && last < count));
        }
    }
}

// ---- the old layout

// ROG XG27UQ: made for the older "ASUS DisplayWidget" app, so its private codes mean other things.
// Codes and values from its owner.
#define OLD_CAPS(positions)                                                                                                           \
    "(model(XG27)vcp(02 04 05 08 10 12 14(05 06 08 0B) 16 18 1A 52 60(0F 10 11 12) 62 72(50 78 96) 86(02 0B) 8A 8D(01 02) " positions \
    "AC AE B6 C6 C8 CC(01 02 03 04 05 06 07 08 09 0A 0C 0D 11 12 14 1A 1E 1F 23 30 31) D6(01 04 05) "                                 \
    "DC(03 0B 0D 0E 11 12 13 14) DF E2(00 01 02 03 04 05) E4(00 01) E6(00 01) E9(00 01) EA(00 01) EB(00 01) "                         \
    "EC(00 01 02 03 04 05 06) EE(00 1E 28 32 3C 5A) EF(00 01 02 03) F0(00 01 02 03 04) F2(01 02) F3(00 01) F4(00 01) "                \
    "F6(00 01 02))mccs_ver(2.2))"
static const char XG27UQ_CAPS[] = OLD_CAPS("95 96 97 98 ");
#define XG27UQ_WITHOUT_VENDOR                                                                                            \
    "10=90/100 12=80/100 14=5/12 16=100/100 18=100/100 1A=100/100 60=15/18 62=50/100 72=0x78/150 8A=50/100 8D=2/2 "      \
    "95=1920/3824 96=1080/2141 97=100/100 98=100/100 CC=4/49 D6=1/5 DC=13/32 E2=0/5 E4=0/1 E6=0/1 E9=0/1 EA=0/1 EB=0/1 " \
    "EC=0/6 EE=0/90 F0=0/4 F2=0/2 F3=0/1 F4=1/1 F6=0/2 FD=0x62/0xFF FF=2/2 "
#define XG27UQ_VALUES XG27UQ_WITHOUT_VENDOR "EF=0/3"
static Monitor *plug_old(void) {
    return plug("ROG XG27UQ", XG27UQ_CAPS, XG27UQ_VALUES);
}

static void test_old_layout_reading(void) {
    static const struct {
        const char *key;
        u8 code;
        const char *text;
    } OLD[] = {
        {"mode", 0xDC, "sRGB"},
        {"gamma", 0x72, "2.2"},
        {"blue-light", 0xF0, "0 / 4"},
        {"shadow-boost", 0xEF, "Off"},
        {"ascr", 0xE4, "Off"},
        {"od", 0xE2, "0 / 5"},
        {"crosshair", 0xEC, "Off"},
        {"crosshair-x", 0x95, "1920 / 3824"},
        {"crosshair-y", 0x96, "1080 / 2141"},
        {"timer", 0xEE, "Off"},
        {"fps-counter", 0xF6, "Off"},
        {"timer-x", 0x97, "100 / 100"},
        {"timer-y", 0x98, "100 / 100"},
    };
    Monitor *m = plug_old();
    CHECK(monitor_layout(m) == LAYOUT_DISPLAYWIDGET);
    for (size_t i = 0; i < COUNT(OLD); i++) {
        CHECK(offers(OLD[i].key) && setting(OLD[i].key)->code == OLD[i].code);
        CHECK_SHOWN(OLD[i].key, OLD[i].text);
    }
    // 0xEB is the lock of the power button here, 0xEA its light and 0xF3 the dimming: nothing may
    // write them as something else.
    size_t private_count = 0;
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_setting(m, id);
        if (!s || !code_is_private(s->code)) continue;
        private_count++;
        bool known = false;
        for (size_t k = 0; k < COUNT(OLD); k++)
            known |= OLD[k].code == s->code && setting_by_key(OLD[k].key) == id;
        CHECK_CASE(known, setting_key(id));
    }
    CHECK(private_count == 8);
    static const char *const GONE[] = {
        "osd", "reset", "kvm", "pixel-cleaning", "hdr", "gameplus-position"};
    for (size_t i = 0; i < COUNT(GONE); i++)
        CHECK(!setting(GONE[i]));

    // 0xEF is also the vendor byte that tells layouts apart, which is remembered; Shadow Boost must
    // not be.
    SET("shadow-boost", "level3");
    CHECK_SHOWN("shadow-boost", "Level 3");
    CHECK(monitor_layout(m) == LAYOUT_DISPLAYWIDGET);

    plug("ROG XG27UQ", OLD_CAPS(""), XG27UQ_VALUES);
    CHECK_OFFERS("crosshair");
    CHECK_HIDES("crosshair-x crosshair-y timer-x timer-y");
}

static void test_old_layout_writing(void) {
    static const struct {
        const char *key, *input, *writes;
    } CASES[] = {
        {"mode", "user", "DC=0x0E"},
        {"mode", "rts", "DC=0x12"},
        {"mode", "fps", "DC=0x13"},
        {"mode", "cinema", "DC=3"},
        {"mode", "scenery", "DC=0x0B"},
        {"mode", "racing", "DC=0x11"},
        {"mode", "srgb", "DC=0x0D"},
        {"mode", "moba", "DC=0x14"},
        {"crosshair", "green-target", "EC=6"},
        {"crosshair", "off", "EC=0"},
        {"timer", "90", "EE=90"},
        {"timer", "off", "EE=0"},
        {"fps-counter", "graph", "F6=2"},
        {"crosshair-x", "+10", "95=1930"},
        {"crosshair-y", "0", "96=0"},
        {"timer-x", "0", "97=0"},
        {"timer-y", "-2", "98=98"},
        {"gamma", "2.5", "72=0x96"},
        {"blue-light", "4", "F0=4"},
        {"shadow-boost", "level2", "EF=2"},
        {"ascr", "on", "E4=1"},
        {"od", "3", "E2=3"},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        plug_old();
        SET(CASES[i].key, CASES[i].input);
        check_writes(__LINE__, CASES[i].key, CASES[i].writes);
    }
    CHECK_REFUSED("crosshair", "cyan-cross-1",
                  NOT_LISTED("ROG XG27UQ", "cyan-cross-1", "crosshair"));
    CHECK_REFUSED("mode", "night-vision", NOT_LISTED("ROG XG27UQ", "night-vision", "mode"));
    CHECK_REFUSED("shadow-boost", "dynamic", NOT_LISTED("ROG XG27UQ", "dynamic", "shadow-boost"));
    CHECK_REFUSED("crosshair-x", "9999", "crosshair-x goes from 0 to 3824");
}

// Changing the crosshair or the counter moves it and its limits.
static void test_old_layout_limits(void) {
    static const struct {
        const char *key, *input, *position;
        u8 code;
    } CASES[] = {
        {"crosshair", "green-target", "crosshair-x", 0x95},
        {"crosshair", "red-dial", "crosshair-y", 0x96},
        {"fps-counter", "number", "timer-x", 0x97},
        {"timer", "30", "timer-y", 0x98},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        plug_old();
        READ(CASES[i].position);
        SET(CASES[i].key, CASES[i].input);
        g_ddc.values[CASES[i].code].max = 5000;
        SET(CASES[i].position, "5000");
        CHECK(g_ddc.values[CASES[i].code].current == 5000);
    }
}

// The limits the monitor reports, and how far its own menu goes: a Dial can go further than it
// says.
static void test_old_layout_edges(void) {
    static const struct {
        const char *crosshair, *key;
        u8 code;
        u16 reported, end;
    } CASES[] = {
        {"red-dial", "crosshair-x", 0x95, 3722, 3774},
        {"red-dial", "crosshair-y", 0x96, 2042, 2094},
        {"green-dial", "crosshair-x", 0x95, 3722, 3774},
        {"green-dial", "crosshair-y", 0x96, 2042, 2094},
        {"green-target", "crosshair-x", 0x95, 3824, 3824},
        {"green-target", "crosshair-y", 0x96, 2141, 2141},
    };
    for (size_t i = 0; i < COUNT(CASES); i++) {
        char text[32], end[8], past[8];
        const char *key = CASES[i].key;
        u8 code = CASES[i].code;
        snprintf(end, sizeof end, "%u", CASES[i].end);
        snprintf(past, sizeof past, "%u", CASES[i].end + 1);
        plug_old();
        SET("crosshair", CASES[i].crosshair);
        set_value(&g_ddc, code, 100, CASES[i].reported);
        snprintf(text, sizeof text, "100 / %s", end);
        CHECK_SHOWN(key, text);
        SET(key, end);
        CHECK(g_ddc.values[code].current == CASES[i].end);
        snprintf(text, sizeof text, "%s / %s", end, end);
        CHECK_SHOWN(key, text);
        CHECK(!write_setting(key, past, false, NULL));
        SET(key, "+100");
        CHECK(g_ddc.values[code].current == CASES[i].end);
        Vcp raw;
        CHECK(monitor_read_code(&g_monitor, code, &raw, NULL) && raw.max == CASES[i].reported);
    }
    plug_old();
    SET("crosshair", "red-crosshair");
    set_value(&g_ddc, 0x95, 3790, 3722); // moved past its limit with the monitor's own menu
    CHECK_SHOWN("crosshair-x", "3790 / 3790");
}

static void test_old_layout_snapshots(void) {
    Monitor *m = plug_old();
    SET("crosshair", "red-dial");
    Snapshot undo = take(FOR_UNDO), profile = take(FOR_PROFILE);
    CHECK(saved_value(&undo, 0xEC) == 1 && saved_value(&profile, 0xEC) == 1);

    // Codes saved from a current monitor must not reach this one.
    static const u8 FOREIGN[] = {0xEB, 0xFD, 0xE6, 0xF3, 0xD6};
    for (size_t i = 0; i < COUNT(FOREIGN); i++) {
        CHECK(!codes_have(&profile.has, FOREIGN[i]));
        snapshot_put(&profile, FOREIGN[i], 1);
    }
    SET("crosshair", "off");
    forget_log();
    CHECK(snapshot_write(m, &profile, true, NULL) == 3);
    // The position too, as a crosshair change may have moved it.
    CHECK_WRITES("95=1920 96=1080 EC=1");
}

static bool offers_private_codes(void) {
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Setting *s = monitor_supported(&g_monitor, id);
        if (s && code_is_private(s->code)) return true;
    }
    return false;
}
static void test_what_makes_an_old_layout(void) {
    static const struct {
        const char *why, *maker, *caps, *values;
    } NOTHING[] = {
        {"no vendor byte", "AUS", XG27UQ_CAPS, XG27UQ_WITHOUT_VENDOR},
        {"no capabilities", "AUS", NULL, XG27UQ_VALUES},
        {"another maker", "XYZ", XG27UQ_CAPS, XG27UQ_VALUES},
    };
    for (size_t i = 0; i < COUNT(NOTHING); i++) {
        plug_by(NOTHING[i].maker, "ROG XG27UQ", NOTHING[i].caps, NOTHING[i].values);
        CHECK_CASE(monitor_layout(&g_monitor) != LAYOUT_DISPLAYWIDGET && !offers_private_codes(),
                   NOTHING[i].why);
    }
    static const char CURRENT_CAPS[] = "(vcp(10 DC(01 02 04 05 06 07 08) E3(00 01) EC(00 01) EF))";
    static const struct {
        const char *why, *name, *caps, *values;
    } CURRENT[] = {
        {"an ASUS vendor byte, though it lists the old modes", "PG49WCD", XG27UQ_CAPS,
         XG27UQ_WITHOUT_VENDOR "EF=0xB1/0x217"},
        {"an ASUS vendor byte", "XG27AQ", CURRENT_CAPS, XG27UQ_WITHOUT_VENDOR "EF=0xB1/0x110"},
        {"the current modes", "XG27AQ", CURRENT_CAPS, XG27UQ_VALUES},
    };
    for (size_t i = 0; i < COUNT(CURRENT); i++) {
        Monitor *m = plug(CURRENT[i].name, CURRENT[i].caps, CURRENT[i].values);
        CHECK_CASE(monitor_layout(m) != LAYOUT_DISPLAYWIDGET, CURRENT[i].why);
        CHECK_CASE(setting("crosshair")->code == 0xE3 && setting("reset")->code == 0xEC,
                   CURRENT[i].why);
    }
}

// ---- finding monitors

static Ddc g_ddcs[8];
static void add_display(const char *id, const char *connector, const char *maker, const char *name,
                        const char *serial, u16 duo_state) {
    Display *d = &g_displays[g_display_count];
    Ddc *ddc = &g_ddcs[g_display_count++];
    *ddc = (Ddc){0};
    if (duo_state) set_value(ddc, 0xF2, duo_state, 0x2FF);
    *d = (Display){.ddc = ddc,
                   .id = id,
                   .connector = connector,
                   .has_edid = true,
                   .edid = edid_of(maker, name)};
    d->edid.has_serial = serial != NULL;
    if (serial) copy_text(d->edid.serial, sizeof d->edid.serial, serial);
}
static const char *found_ids(Arena *a, const Monitor *m, size_t count) {
    StrList ids = {.arena = a};
    for (size_t i = 0; i < count; i++)
        list_push(&ids, m[i].id);
    return list_join(a, &ids, " ");
}

// Both screens of a ZenScreen Duo answer for the same settings, unless they show the same picture
// or one of them is off.
static void test_zenscreen_duo(Arena *a) {
    static const struct {
        u16 state;
        size_t found;
    } CASES[] = {
        {0x0201, 2}, {0x0202, 2}, {0x0205, 3}, {0x02FE, 3}, {0x0101, 3}, {0, 3},
    };
    DdcOptions options = DDC_DEFAULTS;
    for (size_t i = 0; i < COUNT(CASES); i++) {
        size_t count;
        g_display_count = 0;
        add_display("a", NULL, "AUS", "ASUS mq149cd", NULL, CASES[i].state);
        add_display("b", NULL, "AUS", "MQ149CD", NULL, CASES[i].state);
        add_display("c", NULL, "AUS", "XG27ACDMS", NULL, 0x0201);
        Monitor *m = monitors_find(a, &options, &count);
        CHECK(count == CASES[i].found && !g_ddcs[0].closed && g_ddcs[1].closed == (count == 2));
        CHECK_TEXT(m[count - 1].id, "c");
        monitors_close(m, count);
        CHECK(g_ddcs[0].closed && g_ddcs[1].closed && g_ddcs[2].closed);
    }
}

static void test_selecting(Arena *a) {
    static const struct {
        const char *selector, *picked, *error;
    } CASES[] = {
        {NULL, "DP-2", NULL},
        {"0", "DP-2", NULL},
        {" 2 ", "DP-1", NULL},
        {"ALL", "DP-2 HDMI-1 DP-1", NULL},
        {"xg27", "DP-2 HDMI-1", NULL},
        {"dp-1", "DP-1", NULL},
        {"serial2", "HDMI-1", NULL},
        {"/DEV/I2C-7", "HDMI-1", NULL},
        {"3", NULL, "no monitor 3, see 'list'"},
        {"99999999999999999999", NULL, "no monitor matches '99999999999999999999', see 'list'"},
        {"dp", NULL, "no monitor matches 'dp', see 'list'"},
        {"", NULL, "monitor selector cannot be empty"},
        {"  ", NULL, "monitor selector cannot be empty"},
    };
    size_t count, *picked, picked_count;
    DdcOptions options = DDC_DEFAULTS;
    g_display_count = 0;
    add_display("/dev/i2c-5", "DP-1", "DEL", "U2720Q", NULL, 0);
    add_display("/dev/i2c-7", "HDMI-1", "AUS", "XG27UCS", "SERIAL2", 0);
    add_display("/dev/I2C-6", "DP-2", "AUS", "XG27ACDMS", "SERIAL1", 0);
    Monitor *m = monitors_find(a, &options, &count);
    CHECK_TEXT(found_ids(a, m, count), "/dev/I2C-6 /dev/i2c-7 /dev/i2c-5"); // ASUS first
    for (size_t i = 0; i < COUNT(CASES); i++) {
        Err err = {0};
        bool ok = monitors_select(a, m, count, CASES[i].selector, &picked, &picked_count, &err);
        StrList names = {.arena = a};
        for (size_t k = 0; ok && k < picked_count; k++)
            list_push(&names, m[picked[k]].connector);
        const char *want = CASES[i].picked ? CASES[i].picked : CASES[i].error;
        CHECK_TEXT_CASE(ok ? list_join(a, &names, " ") : err.msg, want, CASES[i].selector);
    }
    Err err;
    CHECK(!monitors_select(a, m, 0, "all", &picked, &picked_count, &err));
    CHECK_TEXT(err.msg, "no DDC/CI monitors found");
    monitors_close(m, count);
}

// The capabilities take seconds to read, so they are kept until the firmware changes.
static void test_saved_capabilities(void) {
    static const struct {
        const char *values;
        bool keep_caps;
        int caps_reads;
    } STEPS[] = {
        {"EF=0xB1/0x217 FF=0/103", true, 1},  {"EF=0xB1/0x217 FF=0/103", true, 0},
        {"EF=0xB1/0x217 FF=0/103", false, 1}, {"EF=0xB1/0x217", true, 0},
        {"EF=0xB1/0x217 FF=0/104", true, 1},  {"EF=0xB1/0x217 FF=0/104", true, 0},
    };
    for (size_t i = 0; i < COUNT(STEPS); i++) {
        plug("XG27ACDMS", "(vcp(10 EF))", STEPS[i].values);
        g_monitor.keep_caps = STEPS[i].keep_caps;
        const Caps *caps = monitor_caps(&g_monitor, NULL);
        CHECK(caps && caps_has(caps, 0x10) && g_ddc.caps_reads == STEPS[i].caps_reads);
    }
    Err err;
    plug("XG27ACDMS", NULL, "");
    CHECK(!monitor_caps(&g_monitor, &err));
    CHECK_TEXT(err.msg, "no capabilities");
    plug("PG32UCDM", NULL, ""); // known for not answering, so the program brings the string along
    CHECK(monitor_caps(&g_monitor, NULL));
}

// Such text on the monitor's page or in the output would be broken everywhere.
static void test_damaged_capabilities(Arena *a) {
    caps_cache_save("X::1", "(vcp(10))", NULL);
    CHECK_TEXT(caps_cache_load(a, "X::1", NULL), "(vcp(10))");
    const char *file = config_path(a, "caps_cache.json");
    CHECK(write_text(file, "{\"X::1\":\"(vcp(10))\xFF\"}", NULL));
    CHECK(!caps_cache_load(a, "X::1", NULL));
    caps_cache_clear();
    CHECK(!path_exists(file));
}

// ---- main

int main(void) {
    Arena a = {0};
    const char *folder = use_private_home(&a);
    test_reading();
    test_information();
    test_version_is_read_once();
    test_shared_codes();
    test_sliders();
    test_what_is_read_again();
    test_a_round_reads_each_code_once();
    test_a_monitor_that_stops_answering();
    test_rules_agree();
    test_texts_have_an_end();
    test_choices();
    test_switches_at_once();
    test_failed_writes();
    test_choices_without_capabilities();
    test_what_is_offered();
    test_brand_in_the_name();
    test_random_monitors();
    test_locks();
    test_gains();
    test_proart();
    test_undo();
    test_basic_values();
    test_random_batches();
    test_old_layout_reading();
    test_old_layout_writing();
    test_old_layout_limits();
    test_old_layout_edges();
    test_old_layout_snapshots();
    test_what_makes_an_old_layout();
    test_zenscreen_duo(&a);
    test_selecting(&a);
    test_saved_capabilities();
    test_damaged_capabilities(&a);
    monitor_close(&g_monitor);
    remove_folder(&a, folder);
    arena_release(&a);
    return failures != 0;
}
