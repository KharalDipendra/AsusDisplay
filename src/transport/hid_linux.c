#include "hid.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/hidraw.h>
#include <poll.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

enum { FEATURE_LIMIT = 4096, FLUSH_LIMIT = 32 };

static bool errno_fail(const Hid *h, const char *step, Err *err) {
    return fail(err, "%s: %s%s (os error %d)", h->path, step, strerror(errno), errno);
}

size_t hid_find(const HidFilter *f, Hid *out, size_t max) {
    Arena a = {0};
    StrList names = list_dir(&a, "/sys/class/hidraw");
    size_t n = 0;
    for (size_t i = 0; i < names.len && n < max; i++) {
        Hid h = {0};
        const char *uevent = read_text(&a, str_fmt(&a, "/sys/class/hidraw/%s/device/uevent", names.at[i]));
        if (!uevent || !hid_parse_uevent(uevent, f->vid, f->pid, h.serial)) continue;
        snprintf(h.path, sizeof h.path, "/dev/%s", names.at[i]);
        // Reads wait in poll() instead, so that a report another reader took first cannot block us.
        h.fd = open(h.path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (h.fd >= 0) out[n++] = h;
    }
    arena_release(&a);
    return n;
}

void hid_close(Hid *h) {
    if (h->fd >= 0) close(h->fd);
    h->fd = -1;
}

// ---------------------------------------------------------------- reports

bool hid_write(Hid *h, const u8 *report, size_t len, Err *err) {
    while (len) {
        ssize_t n = write(h->fd, report, len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return errno_fail(h, "", err);
        if (n == 0) return fail(err, "%s: failed to write whole buffer", h->path);
        report += n;
        len -= (size_t)n;
    }
    return true;
}
bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err) { return hid_write(h, report, len, err); }  // the kernel picks the pipe

int hid_read(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err) {
    struct pollfd p = {h->fd, POLLIN, 0};
    int ready;
    do ready = poll(&p, 1, (int)MIN(timeout_ms, (u32)INT_MAX)); while (ready < 0 && errno == EINTR);
    if (ready < 0) { errno_fail(h, "poll: ", err); return -1; }
    if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) { fail(err, "%s: HID device disconnected", h->path); return -1; }
    ssize_t n = ready ? read(h->fd, buf, len) : 0;
    if (n < 0 && errno != EAGAIN) { errno_fail(h, "read: ", err); return -1; }
    if (n > 0) return (int)n;
    fail(err, "%s: HID read timed out", h->path);
    return 0;
}

void hid_flush(Hid *h) {
    u8 report[65];
    for (int i = 0; i < FLUSH_LIMIT && hid_read(h, report, sizeof report, 0, NULL) > 0; i++) {}
}

bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err) {
    if (!len || len > FEATURE_LIMIT) return fail(err, "invalid HID feature report length");
    return ioctl(h->fd, HIDIOCSFEATURE(len), report) >= 0 || errno_fail(h, "HIDIOCSFEATURE failed: ", err);
}
bool hid_get_feature(Hid *h, u8 *report, size_t len, Err *err) {
    if (!len || len > FEATURE_LIMIT) return fail(err, "invalid HID feature report length");
    return ioctl(h->fd, HIDIOCGFEATURE(len), report) >= 0 || errno_fail(h, "HIDIOCGFEATURE failed: ", err);
}
