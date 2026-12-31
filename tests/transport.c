// The parts of the transports that need no hardware: which buses to try, HID matching, addresses
// and headers.
#include "base/buf.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include "bus/ddc.h"
#include "bus/hid.h"
#include "bus/http.h"
#include "bus/i2c_buses.h"
#include "bus/packet.h"
#include <string.h>
#ifndef _WIN32
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#endif

static int g_failed;
static Arena g_arena;

static void check(bool ok, const char *what, const char *detail) {
    if (ok) return;
    err_fmt("FAILED: %s: %s\n", what, detail);
    g_failed++;
}
static void check_text(const char *got, const char *want, const char *what) {
    check(str_eq(got, want), what,
          str_fmt(&g_arena, "got \"%s\", expected \"%s\"", got ? got : "(null)", want));
}

// ---- codes, EDID and DDC/CI messages

static void test_codes(void) {
    CodeSet set = {0};
    static const u8 CODES[] = {0x00, 0x3F, 0x40, 0x7F, 0x80, 0xBF, 0xC0, 0xFF};
    for (size_t i = 0; i < COUNT(CODES); i++)
        codes_add(&set, CODES[i]);
    codes_add(&set, 0xFF);
    check(codes_count(&set) == COUNT(CODES), "codes", "each counts once");
    check(codes_have(&set, 0x40) && !codes_have(&set, 0x41), "codes", "neighbours");
    codes_drop(&set, 0x40);
    codes_drop(&set, 0x41);
    check(codes_count(&set) == COUNT(CODES) - 1 && !codes_have(&set, 0x40), "codes", "dropped");
}

static void put_descriptor(u8 *edid, size_t slot, u8 type, const char *text) {
    u8 *d = edid + 54 + slot * 18;
    d[3] = type;
    memcpy(d + 5, text, MIN(strlen(text), 13));
}

static void test_edid(void) {
    u8 edid[EDID_LEN] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x06, 0xB3};
    Edid e;
    check(edid_parse(edid, sizeof edid, &e) && !e.has_name && !e.has_serial, "EDID", "plain");
    check_text(e.manufacturer, "AUS", "EDID manufacturer");
    put_descriptor(edid, 1, 0xFC, " XG27UQ \n");
    put_descriptor(edid, 2, 0xFF, "S1234567890123");
    check(edid_parse(edid, sizeof edid, &e) && e.has_name && e.has_serial, "EDID", "texts");
    check_text(e.name, "XG27UQ", "EDID name");
    check_text(e.serial, "S123456789012", "EDID serial number without an end mark");
    check(!edid_parse(edid, EDID_LEN - 1, &e), "EDID", "too short");
    edid[7] = 1;
    check(!edid_parse(edid, sizeof edid, &e), "EDID", "wrong start");
}

static void check_packet(Packet p, const char *want) {
    Buf hex = {.arena = &g_arena};
    for (size_t i = 0; i < p.len; i++)
        buf_fmt(&hex, "%02X", p.buf[i]);
    check_text(buf_str(&hex), want, "request");
}

static void test_messages(void) {
    check_packet(packet_get_vcp(0x10), "51820110AC");
    check_packet(packet_set_vcp(0x10, 0x0132), "5184031001329B");
    check_packet(packet_get_caps(0x0120), "5183F301206E");

    u8 answer[VCP_REPLY_LEN] = {0x6E, 0x88, 0x02, 0x00, 0x10, 0x00, 0x01, 0x64, 0x00, 0x32, 0xF3};
    Vcp v = {0};
    check(reply_vcp(answer, sizeof answer, 0x10, &v) == REPLY_OK && v.max == 0x0164
              && v.current == 0x32,
          "reply", "value");
    check(reply_vcp(answer, sizeof answer, 0x12, &v) == REPLY_RETRY, "reply", "to another code");
    check(reply_vcp(answer, sizeof answer - 1, 0x10, &v) == REPLY_RETRY, "reply", "cut off");
    answer[9] ^= 1;
    check(reply_vcp(answer, sizeof answer, 0x10, &v) == REPLY_RETRY, "reply", "damaged");
    answer[9] ^= 1;
    answer[3] = 1;
    answer[10] ^= 1;
    check(reply_vcp(answer, sizeof answer, 0x10, &v) == REPLY_UNSUPPORTED, "reply", "unknown code");
    const u8 nothing[VCP_REPLY_LEN] = {0x6E, 0x80, 0xBE};
    check(reply_vcp(nothing, sizeof nothing, 0x10, &v) == REPLY_RETRY, "reply", "no data yet");

    const u8 caps[] = {0x6E, 0x85, 0xE3, 0x00, 0x20, '(', 'a', 0x31};
    const u8 *text;
    size_t len;
    check(reply_caps(caps, sizeof caps, 0x20, &text, &len) == REPLY_OK && len == 2
              && !memcmp(text, "(a", 2),
          "reply", "capabilities");
    check(reply_caps(caps, sizeof caps, 0x40, &text, &len) == REPLY_RETRY, "reply",
          "another piece of the capabilities");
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
        check(is_gpu_adapter(gpu[i]), "graphics card adapter", gpu[i]);
    for (size_t i = 0; i < COUNT(other); i++)
        check(!is_gpu_adapter(other[i]), "adapter to leave alone", other[i]);
    for (size_t i = 0; i < COUNT(internal); i++)
        check(is_internal_panel(internal[i]), "internal panel", internal[i]);
    for (size_t i = 0; i < COUNT(external); i++)
        check(!is_internal_panel(external[i]), "external output", external[i]);

    static const struct {
        const char *name;
        int bus;
    } buses[] = {
        {"i2c-5", 5},       {"i2c-12", 12},     {"i2c-", NO_BUS},
        {"i2c-5x", NO_BUS}, {"i2c--5", NO_BUS}, {"i2c-99999999999", NO_BUS},
        {"card1", NO_BUS},
    };
    for (size_t i = 0; i < COUNT(buses); i++)
        check(bus_number(buses[i].name) == buses[i].bus, "bus number", buses[i].name);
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
    check_text(chosen(c, COUNT(c), ad, COUNT(ad)), "2 -, 4 DP-1, 9 HDMI-A-1", "buses");
    check_text(chosen(NULL, 0, ad, 2), "3 -, 4 -", "buses without connectors");
    check_text(chosen(NULL, 0, NULL, 0), "", "no buses");
    // An internal panel that shares its bus with an external output does not hide that output.
    Connector shared[] = {{.name = "eDP-1", .aux_bus = 1, .ddc_bus = 2},
                          {.name = "DP-1", .aux_bus = 1, .ddc_bus = NO_BUS}};
    check_text(chosen(shared, 2, NULL, 0), "1 DP-1", "shared bus");
}

static void test_caps_text(void) {
    check_text(caps_text(&g_arena, (u8[]){'(', 'a', ')', 0, ' ', 0}, 6, true), "(a)", "padding");
    check_text(caps_text(&g_arena, (u8[]){'(', 'a', ')', ' ', 0}, 5, false), "(a) ", "space kept");
    check_text(caps_text(&g_arena, (u8[]){'a', 0, 'b', 0x80, 'c'}, 5, true), "a\uFFFDb\uFFFDc",
               "bytes that are not text");
    check_text(caps_text(&g_arena, (u8[]){0, 0}, 2, true), "", "only padding");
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
        check(match == cases[i].match, "uevent match", cases[i].text);
        if (match && cases[i].match) check_text(serial, cases[i].serial, "uevent serial");
    }
    char serial[128], line[400] = "HID_ID=3:B05:1AC8\nHID_UNIQ=";
    memset(line + strlen(line), 'x', 300);
    check(hid_parse_uevent(line, 0x0B05, 0x1AC8, serial) && strlen(serial) == 127, "uevent",
          "long serial number is cut");
}

static void test_hid_filter(void) {
    const HidFilter dial = {.vid = 0x0B05,
                            .pid = 0x1CE0,
                            .usages = {{0xFFC0, 0x0E}, {0xFF00, 0}},
                            .usage_count = 2,
                            .min_feature_len = 32};
    check(hid_fits(&dial, &(HidAbilities){0xFFC0, 0x0E, 0, 32}), "HID filter", "exact usage");
    check(hid_fits(&dial, &(HidAbilities){0xFF00, 0x77, 0, 64}), "HID filter",
          "any usage of a page");
    check(!hid_fits(&dial, &(HidAbilities){0xFFC0, 0x0F, 0, 32}), "HID filter", "wrong usage");
    check(!hid_fits(&dial, &(HidAbilities){0x0001, 0x02, 0, 32}), "HID filter", "mouse collection");
    check(!hid_fits(&dial, &(HidAbilities){0xFFC0, 0x0E, 0, 8}), "HID filter",
          "feature report too short");
    const HidFilter bar = {.min_output_len = 65};
    check(hid_fits(&bar, &(HidAbilities){1, 2, 65, 0})
              && !hid_fits(&bar, &(HidAbilities){1, 2, 64, 0}),
          "HID filter", "output report length");
}

#ifndef _WIN32
// A pipe behaves like hidraw as far as poll() and read() go.
static void test_hid_read(void) {
    int fds[2];
    if (pipe2(fds, O_NONBLOCK)) {
        check(false, "HID read", "no pipe");
        return;
    }
    Hid h = {.path = "/dev/hidraw9", .fd = fds[0]};
    u8 report[8];
    Err err;
    check(hid_read(&h, report, sizeof report, 0, &err) == 0, "HID read", "nothing waiting");
    check(!hid_read_exact(&h, report, sizeof report, 5, &err), "HID read", "timeout");
    check_text(err.msg, "/dev/hidraw9: HID read timed out", "HID timeout text");
    check(write(fds[1], "abcde", 5) == 5 && hid_read(&h, report, 3, 100, &err) == 3
              && !memcmp(report, "abc", 3),
          "HID read", "three bytes");
    check(!hid_read_exact(&h, report, sizeof report, 100, &err), "HID read", "short report");
    check_text(err.msg, "/dev/hidraw9: short HID read (2/8 bytes)", "short report text");
    check(write(fds[1], "abcde", 5) == 5, "HID read", "write");
    hid_flush(&h);
    check(hid_read(&h, report, sizeof report, 0, &err) == 0, "HID flush", "drops what was waiting");
    close(fds[1]);
    check(hid_read(&h, report, sizeof report, 100, &err) == -1, "HID read", "unplugged");
    check_text(err.msg, "/dev/hidraw9: HID device disconnected", "unplugged text");
    check(!hid_set_feature(&h, report, 0, &err)
              && str_eq(err.msg, "invalid HID feature report length"),
          "HID feature", err.msg);
    hid_close(&h);
}
#endif

// ---- HTTP

static void test_good_urls(void) {
    static const struct {
        const char *text;
        bool https;
        const char *host;
        u16 port;
        const char *path;
    } cases[] = {
        {"https://github.com/a/b?c=d", true, "github.com", 443, "/a/b?c=d"},
        {"https://[::1]:8443/v1?x=1#sec", true, "::1", 8443, "/v1?x=1"},
        {"http://[2001:db8::1]/", false, "2001:db8::1", 80, "/"},
        {"https://github.com?foo=bar#baz", true, "github.com", 443, "/?foo=bar"},
        {"https://github.com#frag", true, "github.com", 443, "/"},
        {"http://127.0.0.1:65535", false, "127.0.0.1", 65535, "/"},
        {"https://example.com:0443/x@y", true, "example.com", 443, "/x@y"},
    };
    for (size_t i = 0; i < COUNT(cases); i++) {
        Url u;
        Err err = {0};
        if (!url_parse(&g_arena, cases[i].text, &u, &err)) {
            check(false, cases[i].text, err.msg);
            continue;
        }
        check(u.https == cases[i].https && u.port == cases[i].port, "scheme and port",
              cases[i].text);
        check_text(u.host, cases[i].host, cases[i].text);
        check_text(u.path, cases[i].path, cases[i].text);
    }
}

static void test_bad_urls(void) {
    static const char *const bad[] = {
        "",
        "ftp://github.com/a",
        "file:///etc/passwd",
        "javascript:alert(1)",
        "//github.com/a",
        "HTTPS://github.com",
        "https://",
        "https:///",
        "https://:443/",
        "https://?a=1",
        "https://#frag",
        "https://[]/",
        "https://[::1]:0/",
        "https://example.com:0/x",
        "https://example.com:65536/x",
        "https://example.com:4294967739/x",
        "https://example.com:+443/x",
        "https://example.com:-443/x",
        "https://example.com:/x",
        "https://github.com@evil.com/x",
        "https://user:pass@github.com/x",
        "https://[::1/a",
        "https://::1]/a",
        "https://[::1]evil/a",
        "https://[bad!]/a",
        "https://a:1:2/",
        "https://example.com/a b",
        "https://example.com/\r\nX-Inject: 1",
        "https://example.com/\nX-Inject: 1",
        "https://example.com/\tpath",
        "https://example.com/\u00A0nb",
        "https://example.com/\u2028",
        "https://example.com/\x7F",
    };
    for (size_t i = 0; i < COUNT(bad); i++) {
        Url u;
        check(!url_parse(&g_arena, bad[i], &u, NULL), "address must be refused", bad[i]);
    }
    Err err;
    http_get(&g_arena, "https://example.com:0/x", NULL, 0, 1, &err);
    check_text(err.msg, "invalid port in URL: https://example.com:0/x", "error text");
}

static void test_headers(void) {
    static const struct {
        HttpHeader header;
        bool ok;
    } cases[] = {
        {{"Accept", "application/json"}, true},
        {{"X", ""}, true},
        {{"", "v"}, false},
        {{"Bad:Name", "v"}, false},
        {{"Bad Name", "v"}, false},
        {{"Key\r\n", "v"}, false},
        {{"Key", "val\r\nEvil: 1"}, false},
        {{"Key", "val\nEvil: 1"}, false},
        {{"Key\x7F", "v"}, false},
    };
    for (size_t i = 0; i < COUNT(cases); i++)
        check(http_headers_valid(&cases[i].header, 1, NULL) == cases[i].ok, "header",
              cases[i].header.name);
    // Refused before anything is sent, wherever the bad one stands.
    const HttpHeader mixed[] = {{"Accept", "x"}, {"Key", "a\nb"}};
    Err err;
    check(!http_post_json(&g_arena, "http://127.0.0.1:9/", "{}", mixed, 2, 1, &err), "header",
          "second one is bad");
    check_text(err.msg, "invalid HTTP header value for Key", "header text");
}

static void test_download_refusal(void) {
    const char *file = path_join(&g_arena, temp_dir(&g_arena), "asusdisplay-transport-test");
    write_text(file, "keep", NULL);
    check(!http_download("ftp://example.com/x", file, 1, NULL, NULL), "download", "bad address");
    check_text(read_text(&g_arena, file), "keep", "a refused download leaves the file alone");
    remove_file(file);
}

#ifndef _WIN32
// Nothing listens on port 1, so curl fails before there is any answer. Its reason must reach the
// person.
static void test_no_connection(void) {
    Err err;
    setenv("https_proxy", "http://127.0.0.1:1", 1);
    setenv("no_proxy", "", 1);
    check(!http_get(&g_arena, "https://example.com/", NULL, 0, 5, &err), "no connection",
          "gave an answer");
    check(str_findi(err.msg, "curl") && !str_findi(err.msg, "HTTP 0"), "no connection", err.msg);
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
#endif
    test_good_urls();
    test_bad_urls();
    test_headers();
    test_download_refusal();
#ifndef _WIN32
    test_no_connection();
#endif
    arena_release(&g_arena);
    return g_failed != 0;
}
