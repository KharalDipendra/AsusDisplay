// USB HID devices: hidraw on Linux, SetupAPI and overlapped reads on Windows. The Makefile picks
// one implementation; hid.c holds what needs no device.
#pragma once
#include "base/error.h"

typedef struct {
    char path[512];
    char serial[128]; // empty when the device has none
#ifdef _WIN32
    void *file, *event;
#else
    int fd;
#endif
} Hid;

// ---- finding devices

// A usage of 0 stands for any on that page.
typedef struct {
    u16 page, usage;
} HidUsage;
typedef struct {
    u16 vid, pid;
    // Any of these will do, and none listed means any. Only where HID_CHECKS_USAGES.
    HidUsage usages[4];
    u8 usage_count;
    u16 min_output_len, min_feature_len;
} HidFilter;

// hidraw tells vendor and product but not what an interface is for, so on Linux hid_find() returns
// every interface of a device and the caller has to try them.
#ifdef _WIN32
enum { HID_CHECKS_USAGES = true };
#else
enum { HID_CHECKS_USAGES = false };
#endif

// Opens what it returns. Devices this user may not open are left out.
size_t hid_find(const HidFilter *f, Hid *out, size_t max);
void hid_close(Hid *h);

// ---- reports

bool hid_write(Hid *h, const u8 *report, size_t len, Err *err);
// The same through the control pipe, where the system lets us choose.
bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err);
// Bytes read, -1 on error, 0 when nothing came in time (`err` then says that too). A timeout of 0
// only looks.
int hid_read(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err);
// A shorter report is an error.
bool hid_read_exact(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err);
// Drops input that is already waiting.
void hid_flush(Hid *h);
bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err);
bool hid_get_feature(Hid *h, u8 *report, size_t len, Err *err);

// ---- what a device says about itself (for the implementations and the tests)

typedef struct {
    u16 page, usage, output_len, feature_len;
} HidAbilities;
bool hid_fits(const HidFilter *f, const HidAbilities *device);
// The HID_ID and HID_UNIQ lines of a hidraw uevent file. False if it is another device.
bool hid_parse_uevent(const char *text, u16 vid, u16 pid, char serial[128]);
