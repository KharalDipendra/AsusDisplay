// USB HID devices: hidraw on Linux, SetupAPI and overlapped reads on Windows.
#pragma once
#include "../base/base.h"

typedef struct { u16 page, usage; } HidUsage;
typedef struct {
    u16 vid, pid;
    HidUsage usages[4];        // any of these; none listed means any. Windows only: hidraw does not tell
    u8 usage_count;
    u16 min_output_len, min_feature_len;
} HidFilter;

typedef struct {
    char path[512];
    char serial[128];          // empty when the device has none
    u16 usage_page, usage, output_len, feature_len;  // 0 on Linux
#ifdef _WIN32
    void *file, *event;
#else
    int fd;
#endif
} Hid;

bool hid_caps_match(const HidFilter *f, u16 page, u16 usage, u16 output_len, u16 feature_len);
// HID_ID and HID_UNIQ lines of a hidraw uevent file. False if it is another device.
bool hid_parse_uevent(const char *text, u16 vid, u16 pid, char serial[128]);

size_t hid_find(const HidFilter *f, Hid *out, size_t max);  // opens what it returns; devices it may not open are left out
void hid_close(Hid *h);
bool hid_write(Hid *h, const u8 *report, size_t len, Err *err);
bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err);  // through the control pipe
void hid_flush(Hid *h);                                     // drops input that is already waiting
// Bytes read, -1 on error, 0 when nothing came in time (`err` then says that too). A timeout of 0 only looks.
int hid_read(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err);
bool hid_read_exact(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err);
bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err);
bool hid_get_feature(Hid *h, u8 *report, size_t len, Err *err);
