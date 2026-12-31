// DDC/CI over /dev/i2c-N: plain writes and reads on the monitor's I2C bus, with the pauses the VESA
// standard asks for.
#include "ddc.h"
#include "i2c_buses.h"
#include "packet.h"
#include "base/clock.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/text.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

// Milliseconds, before the user's multiplier.
enum {
    // The monitor prepares its answer; reading earlier returns an empty message.
    REPLY_DELAY = 40,
    // After a set or a piece of the capabilities string, before the next message.
    WRITE_DELAY = 50,
    // After a reply that did not come or made no sense.
    RETRY_DELAY = 50,
};
enum { ATTEMPTS = 4, CAPS_LIMIT = 4096 };
enum { EDID_ADDRESS = 0x50 };

struct Ddc {
    char path[32];
    int fd;      // -1 until the first message
    int address; // where on the bus the kernel sends to; -1 for not chosen yet
    double sleep_multiplier;
    u64 ready_at; // no message before this time, in now_us() terms
    bool is_silent;
};

// ---- timing

static u64 after_ms(const Ddc *d, u32 ms) {
    return now_us() + (u64)(ms * d->sleep_multiplier * 1000.0) + 1;
}
static void wait_until(u64 us) {
    struct timespec t = {(time_t)(us / 1000000), (long)(us % 1000000) * 1000};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL) == EINTR) {
    }
}
static void wait_ms(const Ddc *d, u32 ms) {
    wait_until(after_ms(d, ms));
}

// ---- bytes on the bus

// `step` says what was tried, `hint` what the person can do about it. Uses errno.
static bool bus_fail(const Ddc *d, const char *step, const char *hint, Err *err) {
    return fail(err, "%s: %s%s (os error %d)%s", d->path, step, strerror(errno), errno, hint);
}

static bool open_bus(Ddc *d, Err *err) {
    if (d->fd >= 0) return true;
    d->address = -1;
    d->fd = open(d->path, O_RDWR | O_CLOEXEC);
    if (d->fd >= 0) return true;
    bool denied = errno == EACCES || errno == EPERM;
    return bus_fail(d, "", denied ? " (install the udev rule, see README)" : "", err);
}

static bool select_address(Ddc *d, u8 address, Err *err) {
    if (d->address == address) return true;
    if (ioctl(d->fd, I2C_SLAVE, (unsigned long)address) < 0) {
        char step[24];
        snprintf(step, sizeof step, "select 0x%02X: ", address);
        const char *hint = "";
        if (errno == EBUSY)
            hint = " (bus busy: another DDC tool or the ddcci kernel driver is using it)";
        return bus_fail(d, step, hint, err);
    }
    d->address = address;
    return true;
}

static bool write_bus(const Ddc *d, const u8 *data, size_t len, Err *err) {
    while (len) {
        ssize_t n = write(d->fd, data, len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return bus_fail(d, "write: ", "", err);
        if (n == 0) return fail(err, "%s: write: failed to write whole buffer", d->path);
        data += n;
        len -= (size_t)n;
    }
    return true;
}
static bool read_bus(const Ddc *d, u8 *data, size_t len, Err *err) {
    while (len) {
        ssize_t n = read(d->fd, data, len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return bus_fail(d, "read: ", "", err);
        if (n == 0) return fail(err, "%s: read: failed to fill whole buffer", d->path);
        data += n;
        len -= (size_t)n;
    }
    return true;
}

// Every message goes out through here, so none can come too early after the one before.
static bool send_bytes(Ddc *d, u8 address, const u8 *data, size_t len, Err *err) {
    if (d->ready_at) wait_until(d->ready_at);
    d->ready_at = 0;
    return open_bus(d, err) && select_address(d, address, err) && write_bus(d, data, len, err);
}

// ---- DDC/CI messages

// One try at a request and its reply. Tries after the first give the monitor time to recover.
static bool ask(Ddc *d, const Packet *request, int attempt, u8 *reply, size_t reply_len, Err *err) {
    if (attempt) wait_ms(d, RETRY_DELAY);
    if (!send_bytes(d, DDC_ADDRESS, request->buf, request->len, err)) return false;
    wait_ms(d, REPLY_DELAY);
    return read_bus(d, reply, reply_len, err);
}

static bool bad_reply(const Ddc *d, const u8 *reply, size_t len, Err *err) {
    char hex[CAPS_REPLY_LEN * 4 + 1], *p = hex;
    for (size_t i = 0; i < len; i++)
        p += sprintf(p, "%s%02X", i ? ", " : "", reply[i]);
    return fail(err, "%s: no valid DDC/CI reply ([%s])", d->path, hex);
}

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    Packet request = packet_get_vcp(code);
    u8 reply[VCP_REPLY_LEN];
    d->is_silent = true;
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        if (!ask(d, &request, attempt, reply, sizeof reply, err)) continue;
        d->is_silent = false;
        Reply r = reply_vcp(reply, sizeof reply, code, out);
        if (r == REPLY_OK) return true;
        if (r == REPLY_UNSUPPORTED) return fail(err, "not supported by the monitor");
        bad_reply(d, reply, sizeof reply, err);
    }
    return false;
}

bool ddc_is_silent(const Ddc *d) {
    return d->is_silent;
}

bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    Packet request = packet_set_vcp(code, value);
    bool ok = send_bytes(d, DDC_ADDRESS, request.buf, request.len, err);
    // The caller need not wait for the monitor to finish, only the next message does.
    d->ready_at = after_ms(d, WRITE_DELAY);
    return ok;
}

// Reads the piece that starts at `offset`. Its length is 0 once the string has ended.
static bool read_caps_piece(Ddc *d, u16 offset, u8 *out, size_t *len, Err *err) {
    Packet request = packet_get_caps(offset);
    u8 reply[CAPS_REPLY_LEN];
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        if (!ask(d, &request, attempt, reply, sizeof reply, err)) continue;
        const u8 *data;
        if (reply_caps(reply, sizeof reply, offset, &data, len) == REPLY_OK) {
            memcpy(out, data, *len);
            return true;
        }
        bad_reply(d, reply, sizeof reply, err);
    }
    return false;
}

char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    u8 raw[CAPS_LIMIT + CAPS_REPLY_LEN];
    size_t len = 0;
    while (len < CAPS_LIMIT) {
        size_t got;
        if (!read_caps_piece(d, (u16)len, raw + len, &got, err)) return NULL;
        if (!got) break;
        len += got;
        d->ready_at = after_ms(d, WRITE_DELAY);
    }
    return caps_text(a, raw, len, true);
}

// The EDID chip is plain memory on the same bus: write the offset, read on without a pause.
static bool read_edid(Ddc *d, Edid *out) {
    u8 data[EDID_LEN];
    return send_bytes(d, EDID_ADDRESS, (u8[]){0}, 1, NULL) && read_bus(d, data, sizeof data, NULL)
           && edid_parse(data, sizeof data, out);
}

void ddc_close(Ddc *d) {
    if (d->fd >= 0) close(d->fd);
    d->fd = -1;
}

void ddc_set_sleep_multiplier(Ddc *d, double multiplier) {
    d->sleep_multiplier = sane_sleep_multiplier(multiplier);
}

// ---- finding monitors

static Ddc *new_ddc(Arena *a, int bus, double sleep_multiplier) {
    Ddc *d = NEW(a, Ddc);
    *d = (Ddc){.fd = -1, .address = -1, .sleep_multiplier = sleep_multiplier};
    snprintf(d->path, sizeof d->path, "/dev/i2c-%d", bus);
    return d;
}

static void report_adapters(const Probe *probes, size_t count, const I2cBuses *buses) {
    for (size_t i = 0; i < count; i++) {
        if (probes[i].connector) continue;
        const Adapter *adapter = buses->adapters;
        while (adapter->bus != probes[i].bus)
            adapter++;
        err_fmt("i2c-%d (%s): probing\n", adapter->bus, adapter->name);
    }
}

// What is on this bus. The system may have read the EDID already; otherwise the monitor is asked.
static Display look_at(Arena *a, const Probe *probe, double sleep_multiplier) {
    const Connector *c = probe->connector;
    Ddc *ddc = new_ddc(a, probe->bus, sleep_multiplier);
    Display found = {.ddc = ddc, .id = ddc->path, .connector = c ? str_dup(a, c->name) : NULL};
    if (c && c->has_edid) {
        found.edid = c->edid;
        found.has_edid = true;
    } else {
        found.has_edid = read_edid(ddc, &found.edid);
    }
    return found;
}

Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    Arena scratch = {0};
    bool every_bus = options->bus == NO_BUS;
    Probe asked_for = {options->bus, NULL}, *probes = &asked_for;
    size_t probe_count = 1;
    if (every_bus) {
        I2cBuses buses = find_i2c_buses(&scratch, options->verbose);
        probes = choose_buses(&scratch, &buses, &probe_count);
        if (options->verbose) report_adapters(probes, probe_count, &buses);
    }

    double sleep_multiplier = sane_sleep_multiplier(options->sleep_multiplier);
    Display *out = NEW_ARRAY(a, Display, probe_count);
    size_t n = 0;
    for (size_t i = 0; i < probe_count; i++) {
        Display found = look_at(a, &probes[i], sleep_multiplier);
        // Without an EDID nothing is plugged in there. A bus the user asked for is kept all the
        // same: some adapters hide the EDID.
        if (found.has_edid || !every_bus)
            out[n++] = found;
        else
            ddc_close(found.ddc);
    }
    arena_release(&scratch);
    *count = n;
    return out;
}

// ---- what to try when none was found

// Whether this user can open the buses that should lead to a monitor.
typedef enum { ACCESS_FINE, ACCESS_NO_MODULE, ACCESS_DENIED, ACCESS_NO_NODES } Access;

static Access check_access(Arena *a) {
    I2cBuses buses = find_i2c_buses(a, false);
    if (!buses.adapter_count) return ACCESS_NO_MODULE;
    size_t count;
    const Probe *probes = choose_buses(a, &buses, &count);
    bool denied = false, missing = false;
    for (size_t i = 0; i < count; i++) {
        int fd = open(str_fmt(a, "/dev/i2c-%d", probes[i].bus), O_RDWR | O_CLOEXEC);
        if (fd >= 0) {
            close(fd);
            return ACCESS_FINE;
        }
        if (errno == EACCES || errno == EPERM) denied = true;
        if (errno == ENOENT) missing = true;
    }
    if (denied) return ACCESS_DENIED;
    return missing ? ACCESS_NO_NODES : ACCESS_FINE;
}

// The second text is for the AppImage, which can install the udev rule itself.
static const char *const HINTS[][2] = {
    [ACCESS_FINE] = {NULL, NULL},
    [ACCESS_NO_MODULE] =
        {"The i2c-dev kernel module isn't loaded. Run 'sudo modprobe i2c-dev' (or install the .deb / run ./install.sh), then rescan.",
         "The i2c-dev kernel module isn't loaded. Run the AppImage once with '--setup-udev' (or 'sudo modprobe i2c-dev'), then rescan."},
    [ACCESS_DENIED] =
        {"Permission denied opening /dev/i2c-*. Install the udev rule (reinstall the .deb or run ./install.sh), then rescan.",
         "Permission denied opening /dev/i2c-*. Run the AppImage once in a terminal with '--setup-udev' to install the udev rule, then rescan."},
    [ACCESS_NO_NODES] =
        {"The i2c-dev device nodes (/dev/i2c-*) are missing. Run 'sudo modprobe i2c-dev', then rescan.",
         "The i2c-dev device nodes (/dev/i2c-*) are missing. Run 'sudo modprobe i2c-dev', then rescan."},
};

char *ddc_hint(Arena *a) {
    Arena scratch = {0};
    bool is_appimage = env_get(&scratch, "APPIMAGE") != NULL;
    const char *hint = HINTS[check_access(&scratch)][is_appimage];
    arena_release(&scratch);
    return str_dup(a, hint);
}
