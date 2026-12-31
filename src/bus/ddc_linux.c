// DDC/CI over /dev/i2c-N: plain writes and reads on the monitor's I2C bus, with the pauses the VESA
// standard asks for.
#include "ddc_parts.h"
#include "base/clock.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/file.h"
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
    REPLY_DELAY = 40, // the monitor prepares its answer; reading earlier returns an empty message
    WRITE_DELAY = 50, // after a set or a capabilities fragment, before the next message
    RETRY_DELAY = 50,
    ATTEMPTS = 4,
    CAPS_LIMIT = 4096,
};

struct Ddc {
    char path[32];
    int fd;      // -1 until the first message
    int address; // I2C address the kernel sends to now; -1 for none
    double sleep_multiplier;
    u64 ready_at; // no message before this time, in now_us() terms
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

// ---- bus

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
        return bus_fail(d, step,
                        errno == EBUSY
                            ? " (bus busy: another DDC tool or the ddcci kernel driver is using it)"
                            : "",
                        err);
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

static bool send(Ddc *d, u8 address, const u8 *data, size_t len, Err *err) {
    if (d->ready_at) wait_until(d->ready_at);
    d->ready_at = 0;
    return open_bus(d, err) && select_address(d, address, err) && write_bus(d, data, len, err);
}

// ---- DDC/CI messages

// One try at a request and its reply. Tries after the first give the monitor time to recover.
static bool ask(Ddc *d, const Packet *request, int attempt, u8 *reply, size_t reply_len, Err *err) {
    if (attempt) wait_ms(d, RETRY_DELAY);
    if (!send(d, DDC_ADDRESS, request->buf, request->len, err)) return false;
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
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        if (!ask(d, &request, attempt, reply, sizeof reply, err)) continue;
        Reply r = reply_vcp(reply, sizeof reply, code, out);
        if (r == REPLY_OK) return true;
        if (r == REPLY_UNSUPPORTED) return fail(err, "not supported by the monitor");
        bad_reply(d, reply, sizeof reply, err);
    }
    return false;
}

bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    Packet request = packet_set_vcp(code, value);
    bool ok = send(d, DDC_ADDRESS, request.buf, request.len, err);
    d->ready_at = after_ms(
        d, WRITE_DELAY); // the caller need not wait for it, only the next message does
    return ok;
}

// Reads the fragment that starts at `offset`. Its length is 0 once the string has ended.
static bool read_fragment(Ddc *d, u16 offset, u8 *out, size_t *len, Err *err) {
    Packet request = packet_get_caps(offset);
    u8 reply[CAPS_REPLY_LEN];
    const u8 *data;
    for (int attempt = 0; attempt < ATTEMPTS; attempt++) {
        if (!ask(d, &request, attempt, reply, sizeof reply, err)) continue;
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
    for (size_t got; len < CAPS_LIMIT; len += got) {
        if (!read_fragment(d, (u16)len, raw + len, &got, err)) return NULL;
        if (!got) break;
        d->ready_at = after_ms(d, WRITE_DELAY);
    }
    return caps_text(a, raw, len, true);
}

// The EDID chip is plain memory on the same bus: write the offset, read on without a pause.
static bool read_edid(Ddc *d, Edid *out) {
    u8 data[128];
    return send(d, EDID_ADDRESS, (u8[]){0}, 1, NULL) && read_bus(d, data, sizeof data, NULL)
           && edid_parse(data, sizeof data, out);
}

void ddc_close(Ddc *d) {
    if (d->fd >= 0) close(d->fd);
    d->fd = -1;
}

// ---- finding buses

typedef struct {
    Connector *connectors;
    Adapter *adapters;
    size_t connector_count, adapter_count;
} Buses;

static int aux_bus_of(Arena *a, const char *dir) {
    StrList names = list_dir(a, dir);
    for (size_t i = 0; i < names.len; i++) {
        int bus = bus_number(names.at[i]);
        if (bus != NO_BUS) return bus;
    }
    return NO_BUS;
}
static int ddc_bus_of(Arena *a,
                      const char *dir) { // the ddc entry is a link to the adapter's folder
    char target[256];
    ssize_t len = readlink(path_join(a, dir, "ddc"), target, sizeof target - 1);
    if (len < 0) return NO_BUS;
    target[len] = 0;
    return bus_number(path_name(target));
}
static bool sysfs_edid(Arena *a, const char *dir, Edid *out) {
    Bytes data;
    return read_bytes(a, path_join(a, dir, "edid"), &data, NULL)
           && edid_parse(data.ptr, data.len, out);
}

static void report_connector(const char *entry, const Connector *c) {
    int bus = connector_bus(c);
    if (is_internal_panel(c->name))
        err_fmt("%s: internal panel, skipping\n", entry);
    else if (bus != NO_BUS)
        err_fmt("%s: i2c-%d\n", entry, bus);
    else
        err_fmt("%s: connected, but no I2C bus\n", entry);
}

static void scan_connectors(Arena *a, Buses *b, bool verbose) {
    StrList entries = list_dir(a, "/sys/class/drm");
    b->connectors = NEW_ARRAY(a, Connector, entries.len);
    for (size_t i = 0; i < entries.len; i++) {
        const char *entry = entries.at[i], *dash = strchr(entry, '-'); // "card1-DP-1"
        if (!dash || !str_starts(entry, "card")) continue;
        const char *dir = path_join(a, "/sys/class/drm", entry),
                   *status = read_text(a, path_join(a, dir, "status"));
        if (!status || !str_eq(str_trim(a, status), "connected")) continue;
        Connector *c = &b->connectors[b->connector_count++];
        *c = (Connector){
            .name = dash + 1, .aux_bus = aux_bus_of(a, dir), .ddc_bus = ddc_bus_of(a, dir)};
        c->has_edid = !is_internal_panel(c->name) && sysfs_edid(a, dir, &c->edid);
        if (verbose) report_connector(entry, c);
    }
}

static void scan_adapters(Arena *a, Buses *b) {
    StrList entries = list_dir(a, "/sys/class/i2c-dev");
    b->adapters = NEW_ARRAY(a, Adapter, entries.len);
    for (size_t i = 0; i < entries.len; i++) {
        int bus = bus_number(entries.at[i]);
        if (bus == NO_BUS) continue;
        const char *name = read_text(a, str_fmt(a, "/sys/class/i2c-dev/%s/name", entries.at[i]));
        b->adapters[b->adapter_count++] = (Adapter){bus, name ? str_trim(a, name) : ""};
    }
}

static Probe *find_buses(Arena *a, Buses *b, bool verbose, size_t *count) {
    scan_connectors(a, b, verbose);
    scan_adapters(a, b);
    return choose_buses(a, b->connectors, b->connector_count, b->adapters, b->adapter_count, count);
}

static void report_adapters(const Probe *probes, size_t count, const Buses *b) {
    for (size_t i = 0; i < count; i++) {
        if (probes[i].connector) continue;
        const Adapter *ad = b->adapters;
        while (ad->bus != probes[i].bus)
            ad++;
        err_fmt("i2c-%d (%s): probing\n", ad->bus, ad->name);
    }
}

// ---- finding monitors

static Ddc *new_ddc(Arena *a, int bus, double sleep_multiplier) {
    Ddc *d = NEW(a, Ddc);
    *d = (Ddc){.fd = -1, .address = -1, .sleep_multiplier = sleep_multiplier};
    snprintf(d->path, sizeof d->path, "/dev/i2c-%d", bus);
    return d;
}

Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    Arena scratch = {0};
    Buses buses = {0};
    size_t probe_count = 1;
    Probe chosen = {options->bus, NULL}, *probes = &chosen;
    if (options->bus == NO_BUS) {
        probes = find_buses(&scratch, &buses, options->verbose, &probe_count);
        if (options->verbose) report_adapters(probes, probe_count, &buses);
    }

    Display *out = NEW_ARRAY(a, Display, probe_count);
    size_t n = 0;
    for (const Probe *p = probes; p < probes + probe_count; p++) {
        const Connector *c = p->connector;
        Display found = {
            .ddc = new_ddc(a, p->bus, sane_sleep_multiplier(options->sleep_multiplier))};
        if (c && c->has_edid) {
            found.edid = c->edid;
            found.has_edid = true;
        } else
            found.has_edid = read_edid(found.ddc, &found.edid);
        // Nothing with an EDID is there. A bus the user asked for is kept all the same: some
        // adapters hide the EDID.
        if (!found.has_edid && options->bus == NO_BUS) {
            ddc_close(found.ddc);
            continue;
        }
        found.id = found.ddc->path;
        found.connector = c ? str_dup(a, c->name) : NULL;
        out[n++] = found;
    }
    arena_release(&scratch);
    *count = n;
    return out;
}

static char *permission_hint(Arena *a, bool appimage) {
    return str_dup(
        a,
        appimage
            ? "Permission denied opening /dev/i2c-*. Run the AppImage once in a terminal with '--setup-udev' to install the udev rule, then rescan."
            : "Permission denied opening /dev/i2c-*. Install the udev rule (reinstall the .deb or run ./install.sh), then rescan.");
}
static char *module_hint(Arena *a, bool appimage) {
    return str_dup(
        a,
        appimage
            ? "The i2c-dev kernel module isn't loaded. Run the AppImage once with '--setup-udev' (or 'sudo modprobe i2c-dev'), then rescan."
            : "The i2c-dev kernel module isn't loaded. Run 'sudo modprobe i2c-dev' (or install the .deb / run ./install.sh), then rescan.");
}

char *ddc_hint(Arena *a) {
    Arena scratch = {0};
    Buses buses = {0};
    size_t count;
    const Probe *probes = find_buses(&scratch, &buses, false, &count);
    bool appimage = env_get(&scratch, "APPIMAGE") != NULL;
    bool no_module = !buses.adapter_count, opened = false, denied = false, missing = false;
    for (size_t i = 0; i < count && !no_module; i++) {
        int fd = open(str_fmt(&scratch, "/dev/i2c-%d", probes[i].bus), O_RDWR | O_CLOEXEC);
        if (fd >= 0) {
            opened = true;
            close(fd);
        } else if (errno == EACCES || errno == EPERM)
            denied = true;
        else if (errno == ENOENT)
            missing = true;
    }
    arena_release(&scratch);
    if (no_module) return module_hint(a, appimage);
    if (opened) return NULL;
    if (denied) return permission_hint(a, appimage);
    if (missing)
        return str_dup(
            a,
            "The i2c-dev device nodes (/dev/i2c-*) are missing. Run 'sudo modprobe i2c-dev', then rescan.");
    return NULL;
}
