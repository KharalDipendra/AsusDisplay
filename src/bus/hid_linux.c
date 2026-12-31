// HID through /dev/hidrawN.
#include "hid.h"
#include "base/fd.h"
#include "base/file.h"
#include "base/text.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/hidraw.h>
#include <poll.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

enum { FEATURE_LIMIT = 4096 };

static bool step_fail(const Hid *h, const char *step, Err *err) {
    fail_system(err, step, errno);
    return fail_context(err, "%s", h->path);
}

// ---- finding devices

static bool open_device(Arena *a, const char *name, const HidFilter *f, Hid *out) {
    const char *uevent = read_text(a, str_fmt(a, "/sys/class/hidraw/%s/device/uevent", name));
    *out = (Hid){.fd = -1};
    if (!uevent || !hid_parse_uevent(uevent, f->vid, f->pid, out->serial)) return false;
    snprintf(out->path, sizeof out->path, "/dev/%s", name);
    // Reads wait in poll() instead, so that a report another reader took first cannot block us.
    out->fd = open(out->path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    return out->fd >= 0;
}

size_t hid_find(const HidFilter *f, Hid *out, size_t max) {
    Arena a = {0};
    StrList names = list_dir(&a, "/sys/class/hidraw");
    size_t n = 0;
    for (size_t i = 0; i < names.len && n < max; i++)
        if (open_device(&a, names.at[i], f, &out[n])) n++;
    arena_release(&a);
    return n;
}

void hid_close(Hid *h) {
    if (h->fd >= 0) close(h->fd);
    h->fd = -1;
}

// ---- reports

bool hid_write(Hid *h, const u8 *report, size_t len, Err *err) {
    return write_fd(h->fd, report, len) || step_fail(h, NULL, err);
}
// The kernel picks the pipe.
bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err) {
    return hid_write(h, report, len, err);
}

// 1 when a report is waiting, 0 when none came in time, -1 on error.
static int wait_for_report(Hid *h, u32 timeout_ms, Err *err) {
    struct pollfd p = {h->fd, POLLIN, 0};
    int ready;
    do
        ready = poll(&p, 1, (int)MIN(timeout_ms, (u32)INT_MAX));
    while (ready < 0 && errno == EINTR);
    if (ready < 0) {
        step_fail(h, "poll", err);
        return -1;
    }
    if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) {
        fail(err, "%s: HID device disconnected", h->path);
        return -1;
    }
    return ready;
}

int hid_read(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err) {
    int ready = wait_for_report(h, timeout_ms, err);
    if (ready < 0) return -1;
    ssize_t n = ready ? read(h->fd, buf, len) : 0;
    if (n > 0) return (int)n;
    if (n < 0 && errno != EAGAIN) {
        step_fail(h, "read", err);
        return -1;
    }
    fail(err, "%s: HID read timed out", h->path);
    return 0;
}

void hid_flush(Hid *h) {
    enum { MOST = 32 }; // a device that never stops sending must not hold us here
    u8 report[65];
    for (int i = 0; i < MOST; i++)
        if (hid_read(h, report, sizeof report, 0, NULL) <= 0) return;
}

bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err) {
    if (!len || len > FEATURE_LIMIT) return fail(err, "invalid HID feature report length");
    return ioctl(h->fd, HIDIOCSFEATURE(len), report) >= 0
           || step_fail(h, "HIDIOCSFEATURE failed", err);
}
bool hid_get_feature(Hid *h, u8 *report, size_t len, Err *err) {
    if (!len || len > FEATURE_LIMIT) return fail(err, "invalid HID feature report length");
    return ioctl(h->fd, HIDIOCGFEATURE(len), report) >= 0
           || step_fail(h, "HIDIOCGFEATURE failed", err);
}
