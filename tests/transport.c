// The parts of the transports that need no hardware: messages, which buses to try, HID matching.
#include "check.h"
#include "base/buf.h"
#include "bus/ddc.h"
#include "bus/hid.h"
#include "bus/i2c_buses.h"
#include "bus/packet.h"
#include <string.h>
#ifndef _WIN32
#include <fcntl.h>
#endif

static Arena g_arena;
// For a loop over cases: says which one.
#define CHECK_CASE(ok, name) check(__FILE__, __LINE__, ok, name)

// ---- codes, EDID and DDC/CI messages

static void test_codes(void) {
    CodeSet set = {0};
    static const u8 CODES[] = {0x00, 0x3F, 0x40, 0x7F, 0x80, 0xBF, 0xC0, 0xFF};
    for (size_t i = 0; i < COUNT(CODES); i++)
        codes_add(&set, CODES[i]);
    codes_add(&set, 0xFF);
    CHECK(codes_count(&set) == COUNT(CODES));
    CHECK(codes_have(&set, 0x40) && !codes_have(&set, 0x41));
    codes_drop(&set, 0x40);
    codes_drop(&set, 0x41);
    CHECK(codes_count(&set) == COUNT(CODES) - 1 && !codes_have(&set, 0x40));
}

static void put_descriptor(u8 *edid, size_t slot, u8 type, const char *text) {
    u8 *d = edid + 54 + slot * 18;
    d[3] = type;
    memcpy(d + 5, text, MIN(strlen(text), 13));
}

static void test_edid(void) {
    u8 edid[EDID_LEN] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x06, 0xB3};
    Edid e;
    CHECK(edid_parse(edid, sizeof edid, &e) && !e.has_name && !e.has_serial);
    CHECK_TEXT(e.manufacturer, "AUS");
    put_descriptor(edid, 1, 0xFC, " XG27UQ \n");
    put_descriptor(edid, 2, 0xFF, "S1234567890123");
    CHECK(edid_parse(edid, sizeof edid, &e) && e.has_name && e.has_serial);
    CHECK_TEXT(e.name, "XG27UQ");
    CHECK_TEXT(e.serial, "S123456789012");
    CHECK(!edid_parse(edid, EDID_LEN - 1, &e));
    edid[7] = 1;
    CHECK(!edid_parse(edid, sizeof edid, &e));
}

static void check_packet(Packet p, const char *want) {
    Buf hex = {.arena = &g_arena};
    for (size_t i = 0; i < p.len; i++)
        buf_fmt(&hex, "%02X", p.buf[i]);
    CHECK_TEXT(buf_str(&hex), want);
}

static void test_messages(void) {
    check_packet(packet_get_vcp(0x10), "51820110AC");
    check_packet(packet_set_vcp(0x10, 0x0132), "5184031001329B");
    check_packet(packet_get_caps(0x0120), "5183F301206E");

    u8 answer[VCP_REPLY_LEN] = {0x6E, 0x88, 0x02, 0x00, 0x10, 0x00, 0x01, 0x64, 0x00, 0x32, 0xF3};
    Vcp v = {0};
    CHECK(reply_vcp(answer, sizeof answer, 0x10, &v) == REPLY_OK && v.max == 0x0164
          && v.current == 0x32);
    CHECK(reply_vcp(answer, sizeof answer, 0x12, &v) == REPLY_RETRY);
    CHECK(reply_vcp(answer, sizeof answer - 1, 0x10, &v) == REPLY_RETRY);
    answer[9] ^= 1;
    CHECK(reply_vcp(answer, sizeof answer, 0x10, &v) == REPLY_RETRY);
    answer[9] ^= 1;
    answer[3] = 1;
    answer[10] ^= 1;
    CHECK(reply_vcp(answer, sizeof answer, 0x10, &v) == REPLY_UNSUPPORTED);
    const u8 nothing[VCP_REPLY_LEN] = {0x6E, 0x80, 0xBE};
    CHECK(reply_vcp(nothing, sizeof nothing, 0x10, &v) == REPLY_RETRY);

    const u8 caps[] = {0x6E, 0x85, 0xE3, 0x00, 0x20, '(', 'a', 0x31};
    const u8 *text;
    size_t len;
    CHECK(reply_caps(caps, sizeof caps, 0x20, &text, &len) == REPLY_OK && len == 2
          && !memcmp(text, "(a", 2));
    CHECK(reply_caps(caps, sizeof caps, 0x40, &text, &len) == REPLY_RETRY);
}

// ---- buses

static void test_names(void) {
    static const char *const gpu[] = {
        "DPDDC-A",        "dpddc-b", "NVIDIA i2c adapter 1", "AMDGPU DM aux hw bus 0",
        "i915 gmbus dpc", "DPMST"};
    static const char *const other[] = {"SMBus PIIX4 adapter",
                                        "NVIDIA SMBus adapter",
                                        "Synopsys DesignWare I2C",
                                        "SPD EEPROM bus",
                                        "Unknown",
                                        ""};
    static const char *const internal[] = {"eDP-1", "EDP-2", "LVDS-1", "lvds-2", "DSI-1", "dsi-0"};
    static const char *const external[] = {"DP-1", "HDMI-A-1", "DVI-D-1", "VGA-1", "ED", ""};
    for (size_t i = 0; i < COUNT(gpu); i++)
        CHECK_CASE(is_gpu_adapter(gpu[i]), gpu[i]);
    for (size_t i = 0; i < COUNT(other); i++)
        CHECK_CASE(!is_gpu_adapter(other[i]), other[i]);
    for (size_t i = 0; i < COUNT(internal); i++)
        CHECK_CASE(is_internal_panel(internal[i]), internal[i]);
    for (size_t i = 0; i < COUNT(external); i++)
        CHECK_CASE(!is_internal_panel(external[i]), external[i]);

    static const struct {
        const char *name;
        int bus;
    } buses[] = {
        {"i2c-5", 5},       {"i2c-12", 12},     {"i2c-", NO_BUS},
        {"i2c-5x", NO_BUS}, {"i2c--5", NO_BUS}, {"i2c-99999999999", NO_BUS},
        {"card1", NO_BUS},
    };
    for (size_t i = 0; i < COUNT(buses); i++)
        CHECK_CASE(bus_number(buses[i].name) == buses[i].bus, buses[i].name);
}

static const char *chosen(Connector *c, size_t connectors, Adapter *ad, size_t adapters) {
    size_t count;
    Probe *p = choose_buses(&g_arena, &(I2cBuses){c, ad, connectors, adapters}, &count);
    Buf b = {.arena = &g_arena};
    for (size_t i = 0; i < count; i++)
        buf_fmt(&b, "%s%d %s", i ? ", " : "", p[i].bus,
                p[i].connector ? p[i].connector->name : "-");
    return buf_str(&b);
}

static void test_choosing(void) {
    Connector c[] = {
        {.name = "HDMI-A-1", .aux_bus = NO_BUS, .ddc_bus = 9},
        {.name = "DP-1",
         .aux_bus = 4,
         .ddc_bus = 3}, // AUX is preferred, its other bus not probed again
        {.name = "eDP-1", .aux_bus = 6, .ddc_bus = 7}, // neither bus may be touched
        {.name = "DP-2", .aux_bus = NO_BUS, .ddc_bus = NO_BUS},
    };
    Adapter ad[] = {
        {3, "AMDGPU DM i2c hw bus 3"},         {4, "AMDGPU DM aux hw bus 0"},
        {6, "AMDGPU DM aux hw bus 2"},         {7, "AMDGPU DM i2c hw bus 7"},
        {9, "AMDGPU DM i2c hw bus 9"},         {0, "SMBus I801 adapter"},
        {2, "NVIDIA i2c adapter 2 at 1:00.0"}, {2, "NVIDIA i2c adapter 2 at 1:00.0"},
    };
    CHECK_TEXT(chosen(c, COUNT(c), ad, COUNT(ad)), "2 -, 4 DP-1, 9 HDMI-A-1");
    CHECK_TEXT(chosen(NULL, 0, ad, 2), "3 -, 4 -");
    CHECK_TEXT(chosen(NULL, 0, NULL, 0), "");
    // An internal panel that shares its bus with an external output does not hide that output.
    Connector shared[] = {{.name = "eDP-1", .aux_bus = 1, .ddc_bus = 2},
                          {.name = "DP-1", .aux_bus = 1, .ddc_bus = NO_BUS}};
    CHECK_TEXT(chosen(shared, 2, NULL, 0), "1 DP-1");
}

static void test_caps_text(void) {
    CHECK_TEXT(caps_text(&g_arena, (u8[]){'(', 'a', ')', 0, ' ', 0}, 6, true), "(a)");
    CHECK_TEXT(caps_text(&g_arena, (u8[]){'(', 'a', ')', ' ', 0}, 5, false), "(a) ");
    CHECK_TEXT(caps_text(&g_arena, (u8[]){'a', 0, 'b', 0x80, 'c'}, 5, true), "a\uFFFDb\uFFFDc");
    CHECK_TEXT(caps_text(&g_arena, (u8[]){0, 0}, 2, true), "");
}

// ---- HID

static void test_uevent(void) {
    static const struct {
        const char *text;
        bool match;
        const char *serial;
    } cases[] = {
        {"HID_ID=0003:00000B05:00001AC8\nHID_UNIQ=SN1\n", true, "SN1"},
        {"DRIVER=hid-generic\r\nHID_ID=0003:00000b05:00001ac8\r\nHID_UNIQ= SN 1 \r\n", true,
         "SN 1"},
        {"HID_ID=0003:00000B05:00001AC8\nHID_UNIQ=\n", true, ""},
        {"HID_ID=0003:00000B05:00001AC8", true, ""},
        {"HID_ID=0003:00000B05:00001CE0\nHID_UNIQ=SN1\n", false, NULL},
        {"HID_ID=0003:100000B05:00001AC8\n", false, NULL},
        {"HID_ID=0003:00000B05\n", false, NULL},
        {"HID_ID=0003::\n", false, NULL},
        {"HID_ID\nHID_UNIQ\n", false, NULL},
        {"", false, NULL},
    };
    for (size_t i = 0; i < COUNT(cases); i++) {
        char serial[128];
        bool match = hid_parse_uevent(cases[i].text, 0x0B05, 0x1AC8, serial);
        CHECK_CASE(match == cases[i].match, cases[i].text);
        if (match && cases[i].match) CHECK_TEXT(serial, cases[i].serial);
    }
    char serial[128], line[400] = "HID_ID=3:B05:1AC8\nHID_UNIQ=";
    memset(line + strlen(line), 'x', 300);
    CHECK(hid_parse_uevent(line, 0x0B05, 0x1AC8, serial) && strlen(serial) == 127);
}

static void test_hid_filter(void) {
    const HidFilter dial = {.vid = 0x0B05,
                            .pid = 0x1CE0,
                            .usages = {{0xFFC0, 0x0E}, {0xFF00, 0}},
                            .usage_count = 2,
                            .min_feature_len = 32};
    CHECK(hid_fits(&dial, &(HidAbilities){0xFFC0, 0x0E, 0, 32}));
    CHECK(hid_fits(&dial, &(HidAbilities){0xFF00, 0x77, 0, 64}));
    CHECK(!hid_fits(&dial, &(HidAbilities){0xFFC0, 0x0F, 0, 32}));
    CHECK(!hid_fits(&dial, &(HidAbilities){0x0001, 0x02, 0, 32}));
    CHECK(!hid_fits(&dial, &(HidAbilities){0xFFC0, 0x0E, 0, 8}));
    const HidFilter bar = {.min_output_len = 65};
    CHECK(hid_fits(&bar, &(HidAbilities){1, 2, 65, 0})
          && !hid_fits(&bar, &(HidAbilities){1, 2, 64, 0}));
}

#ifndef _WIN32
// A pipe behaves like hidraw as far as poll() and read() go.
static void test_hid_read(void) {
    int fds[2];
    if (pipe2(fds, O_NONBLOCK)) {
        CHECK(false);
        return;
    }
    Hid h = {.path = "/dev/hidraw9", .fd = fds[0]};
    u8 report[8];
    Err err;
    CHECK(hid_read(&h, report, sizeof report, 0, &err) == 0);
    CHECK(!hid_read_exact(&h, report, sizeof report, 5, &err));
    CHECK_TEXT(err.msg, "/dev/hidraw9: HID read timed out");
    CHECK(write(fds[1], "abcde", 5) == 5 && hid_read(&h, report, 3, 100, &err) == 3
          && !memcmp(report, "abc", 3));
    CHECK(!hid_read_exact(&h, report, sizeof report, 100, &err));
    CHECK_TEXT(err.msg, "/dev/hidraw9: short HID read (2/8 bytes)");
    CHECK(write(fds[1], "abcde", 5) == 5);
    hid_flush(&h);
    CHECK(hid_read(&h, report, sizeof report, 0, &err) == 0);
    close(fds[1]);
    CHECK(hid_read(&h, report, sizeof report, 100, &err) == -1);
    CHECK_TEXT(err.msg, "/dev/hidraw9: HID device disconnected");
    CHECK(!hid_set_feature(&h, report, 0, &err)
          && str_eq(err.msg, "invalid HID feature report length"));
    hid_close(&h);
}
#else
// The system's reason belongs into every message.
static void test_hid_reports(void) {
    Hid h = {.path = "lamp", .file = INVALID_HANDLE_VALUE};
    u8 report[8] = {0};
    Err err = {0};
    CHECK(!hid_set_output(&h, report, sizeof report, &err)
          && str_starts(err.msg, "lamp: HidD_SetOutputReport failed: ")
          && str_findi(err.msg, "(os error "));
    CHECK(!hid_set_feature(&h, report, sizeof report, &err)
          && str_starts(err.msg, "lamp: HidD_SetFeature failed: ")
          && str_findi(err.msg, "(os error "));
    CHECK(!hid_get_feature(&h, report, sizeof report, &err)
          && str_starts(err.msg, "lamp: HidD_GetFeature failed: ")
          && str_findi(err.msg, "(os error "));
}
#endif

int main(void) {
    test_codes();
    test_edid();
    test_messages();
    test_names();
    test_choosing();
    test_caps_text();
    test_uevent();
    test_hid_filter();
#ifndef _WIN32
    test_hid_read();
#else
    test_hid_reports();
#endif
    arena_release(&g_arena);
    return failures != 0;
}
