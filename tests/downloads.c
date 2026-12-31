// What is fetched from the internet, each kind on a thread of its own.
#include "desk_stand_in.h"
#include "service/downloads.h"
#include <stdatomic.h>
#include <string.h>

// ---- the internet

static struct {
    // Nothing gets through while this is on.
    atomic_bool is_held;
    atomic_bool is_down;
    // How many of a kind were under way at the same time, and how many at most.
    atomic_int now, most;
    atomic_int ended;
    // The first letters of the models in the order in which they were asked for.
    char order[16];
    atomic_int checks;
} net;

static void wait_for_net(void) {
    int now = atomic_fetch_add(&net.now, 1) + 1;
    if (now > net.most) net.most = now;
    while (net.is_held)
        sleep_ms(1);
    atomic_fetch_sub(&net.now, 1);
}

bool firmware_check(Arena *a, const char *model, Firmware installed, FirmwareCheck *out, Err *err) {
    (void)a;
    wait_for_net();
    net.order[net.checks % 15] = *model;
    net.checks++;
    *out = (FirmwareCheck){
        .model = model, .installed = installed, .up_to_date = installed.version == 105};
    return !net.is_down || fail(err, "no connection");
}
char *firmware_download(Arena *a, const char *url, const char *dir, Err *err) {
    wait_for_net();
    if (!net.is_down) return str_fmt(a, "%s/%s", dir, url);
    fail(err, "no connection");
    return NULL;
}
bool color_report_fetch(Arena *a, const char *serial, ColorReport *out, Err *err) {
    wait_for_net();
    if (net.is_down) return fail(err, "no connection");
    *out = (ColorReport){.model = "PA32UCDM", .serial = str_dup(a, serial)};
    return true;
}
bool update_check(Arena *a, UpdateInfo *out, Err *err) {
    wait_for_net();
    atomic_fetch_add(&net.ended, 1);
    if (net.is_down) return fail(err, "no connection");
    *out = (UpdateInfo){.tag = str_dup(a, "v9.0.0"), .available = true};
    return true;
}
bool update_apply(Arena *a, const UpdateInfo *u, bool relaunch_gui, bool interactive,
                  UpdateOutcome *out, Err *err) {
    wait_for_net();
    CHECK(relaunch_gui && !interactive);
    if (net.is_down) return fail(err, "no connection");
    *out = (UpdateOutcome){.restarting = true, .message = str_fmt(a, "%s is in", u->tag)};
    return true;
}

// ---- the desk

static Arena arena;

static void begin(void) {
    open_desk();
    add_monitor("a", "PA32UCDM", "(vcp(10))", "10=50/100 FF=0/105");
    add_monitor("b", "XG27ACDMS", "(vcp(10))", "10=50/100 FF=0/104");
    add_monitor("c", "XG27ACDMS", "(vcp(10))", "10=50/100");
    copy_text(monitors[0].edid.serial, sizeof monitors[0].edid.serial, "S1");
    monitors[0].edid.has_serial = true;
}
static void request(RequestKind kind, MonitorHandle monitor) {
    Request r = {.kind = kind, .monitor = monitor};
    if (kind == REQUEST_DOWNLOAD_FIRMWARE) {
        r.download_firmware.url = "file.zip";
        r.download_firmware.folder = "/tmp";
    } else if (kind == REQUEST_INSTALL_UPDATE) {
        r.install_update.tag = "v9.0.0";
    }
    CHECK(downloads_request(&desk, &r));
}
static void expect(const char *last, const char *want) {
    CHECK_TEXT(take_notes_with(&arena, last), want);
}

static void test_answers(void) {
    request(REQUEST_CHECK_FIRMWARE, 0);
    expect("firmware 0", "message PA32UCDM firmware is up to date; firmware 0 PA32UCDM; ");
    request(REQUEST_CHECK_FIRMWARE, 1);
    expect("firmware 1", "message Firmware update available for XG27ACDMS; firmware 1 XG27ACDMS; ");
    request(REQUEST_CHECK_FIRMWARE, 2);
    expect("error", "error Firmware check failed: couldn't read firmware version from XG27ACDMS; ");
    request(REQUEST_DOWNLOAD_FIRMWARE, NO_MONITOR);
    expect("message", "message Downloaded firmware to /tmp/file.zip; ");
    request(REQUEST_COLOR_REPORT, 0);
    expect("colour", "message Loaded factory report for PA32UCDM; colour report 0 S1; ");
    request(REQUEST_COLOR_REPORT, 1);
    expect("error", "error Monitor serial number missing from EDID; ");
    downloads_check_update(true);
    expect("update", "update v9.0.0 by hand; ");
    downloads_check_update(false);
    expect("update", "update v9.0.0; ");
    request(REQUEST_INSTALL_UPDATE, NO_MONITOR);
    expect("done", "Downloading v9.0.0…; update done: v9.0.0 is in; ");

    // Nothing to do for a monitor that is not there.
    request(REQUEST_CHECK_FIRMWARE, 9);
    request(REQUEST_COLOR_REPORT, NO_MONITOR);
    CHECK_TEXT(take_notes(&arena), "");
    CHECK(!downloads_request(&desk, &(Request){.kind = REQUEST_READ}));
}

static void test_failures(void) {
    net.is_down = true;
    request(REQUEST_DOWNLOAD_FIRMWARE, NO_MONITOR);
    expect("error", "error Firmware download failed: no connection; ");
    request(REQUEST_CHECK_FIRMWARE, 0);
    expect("error", "error Firmware check failed: no connection; ");
    request(REQUEST_COLOR_REPORT, 0);
    expect("error", "error Color report unavailable: no connection; ");
    request(REQUEST_INSTALL_UPDATE, NO_MONITOR);
    expect("failed", "Downloading v9.0.0…; update failed: no connection; ");
    int ended = net.ended;
    downloads_check_update(false); // keeps that to itself
    downloads_check_update(true);
    expect("check", "no update check: no connection; ");
    CHECK(net.ended == ended + 2);
    net.is_down = false;
}

// Jobs of a kind wait for each other, in order. Other kinds do not wait for them.
static void test_lines(void) {
    memset(net.order, 0, sizeof net.order);
    net.checks = net.most = 0;
    net.is_held = true;
    for (MonitorHandle h = 0; h < 2; h++)
        for (int i = 0; i < 3; i++)
            request(REQUEST_CHECK_FIRMWARE, h);
    while (net.now < 1)
        sleep_ms(1);
    sleep_ms(20);
    CHECK(net.now == 1);
    downloads_check_update(true);
    while (net.now < 2)
        sleep_ms(1);
    net.is_held = false;
    for (int i = 0; i < 5000 && net.checks < 6; i++)
        sleep_ms(1);
    CHECK_TEXT(net.order, "PPPXXX");
    CHECK(net.most == 2);
}

int main(void) {
    begin();
    test_answers();
    test_failures();
    test_lines();
    // The threads end by themselves right after their last event.
    sleep_ms(50);
    clear_desk();
    arena_release(&arena);
    return failures != 0;
}
