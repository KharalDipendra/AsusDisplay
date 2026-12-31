// Simulated monitors for Linux: a library for LD_PRELOAD that answers for /dev/i2c-N, /dev/hidrawN
// and parts of /sys/class. README.md has the format of the device files. Each file is read again
// for every packet, so a test can change a monitor while a program is running, and two programs can
// share one.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef uint8_t u8;
typedef uint16_t u16;

enum {
    MAX_TEXT = 32 * 1024,
    MAX_HANDLES = 64,
    MAX_DEVICES = 64,
    DDC = 0x37,
    EDID = 0x50,
    HOST = 0x51
};

// The C library's own version of a function that this file replaces.
#define REAL(name) ((__typeof__(&name))dlsym(RTLD_NEXT, #name))

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

// ---- device files

typedef enum { MONITOR, LIGHT_BAR, DIAL } DeviceKind;
typedef struct {
    DeviceKind kind;
    char stem[64], path[512];
} Device;

static const char *folder(void) {
    const char *f = getenv("FAKE_MONITORS");
    return f && *f ? f : NULL;
}

static bool load(const char *path, char *text, size_t cap) {
    int fd = REAL(open)(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    size_t len = 0;
    ssize_t n;
    while (len < cap - 1 && (n = REAL(read)(fd, text + len, cap - 1 - len)) > 0)
        len += (size_t)n;
    REAL(close)(fd);
    text[len] = 0;
    return true;
}

static void save(const char *path, const char *text, size_t len) {
    char temp[600];
    snprintf(temp, sizeof temp, "%s.%d.tmp", path, (int)getpid());
    int fd = REAL(open)(temp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return;
    bool complete = REAL(write)(fd, text, len) == (ssize_t)len;
    REAL(close)(fd);
    if (complete) rename(temp, path);
}

// The text after the nth line that starts with `key`, up to the end of the line. NULL when there is
// none.
static const char *line_value(const char *text, const char *key, int nth, size_t *len) {
    size_t key_len = strlen(key);
    for (const char *line = text; *line;) {
        size_t line_len = strcspn(line, "\r\n");
        const char *value = line + strspn(line, " \t");
        const char *end = line + line_len;
        if ((size_t)(end - value) > key_len && !strncmp(value, key, key_len)
            && strchr(" \t", value[key_len]) && nth-- == 0) {
            value += key_len;
            while (value < end && strchr(" \t", *value))
                value++;
            while (end > value && strchr(" \t", end[-1]))
                end--;
            *len = (size_t)(end - value);
            return value;
        }
        line += line_len;
        line += strspn(line, "\r\n");
    }
    return NULL;
}

static bool value_of(const char *text, const char *key, char *out, size_t cap,
                     const char *fallback) {
    size_t len;
    const char *value = line_value(text, key, 0, &len);
    if (!value) {
        snprintf(out, cap, "%s", fallback);
        return false;
    }
    snprintf(out, cap, "%.*s", (int)len, value);
    return true;
}

static long number_of(const char *text, const char *key, long fallback) {
    char value[32];
    return value_of(text, key, value, sizeof value, "") ? strtol(value, NULL, 0) : fallback;
}

// True when the file has this fault. `number` receives what follows its name, 0 if nothing does.
static bool has_fault(const char *text, const char *name, long *number) {
    size_t len, name_len = strlen(name);
    const char *value;
    for (int i = 0; (value = line_value(text, "fault", i, &len)); i++) {
        if (len < name_len || strncmp(value, name, name_len)
            || (len > name_len && value[name_len] != ' '))
            continue;
        if (number) *number = len > name_len ? strtol(value + name_len, NULL, 0) : 0;
        return true;
    }
    return false;
}

static bool is_refused(const char *text, u8 code) {
    char fault[24];
    snprintf(fault, sizeof fault, "unsupported %02X", code);
    return has_fault(text, fault, NULL);
}

static const char *find_vcp(const char *text, u8 code, size_t *len, unsigned *current,
                            unsigned *max) {
    char key[8];
    snprintf(key, sizeof key, "vcp %02X", code);
    const char *value = line_value(text, key, 0, len);
    return value && !is_refused(text, code)
                   && sscanf(value, "%i %i", (int *)current, (int *)max) == 2
               ? value
               : NULL;
}

// Replaces the value of a line, or of the first `value_len` bytes at `value`, and saves the file.
static void replace(const Device *d, const char *text, const char *value, size_t value_len,
                    const char *with) {
    static char changed[MAX_TEXT + 256];
    int len = snprintf(changed, sizeof changed, "%.*s%s%s", (int)(value - text), text, with,
                       value + value_len);
    if (len > 0 && (size_t)len < sizeof changed) save(d->path, changed, (size_t)len);
}

static void replace_line(const Device *d, const char *key, const char *with) {
    static char text[MAX_TEXT];
    size_t len;
    if (!load(d->path, text, sizeof text)) return;
    const char *value = line_value(text, key, 0, &len);
    if (value) replace(d, text, value, len, with);
}

__attribute__((format(printf, 2, 3))) static void log_write(const Device *d, const char *format,
                                                            ...) {
    char line[256], path[512];
    int len = snprintf(line, sizeof line, "%s ", d->stem);
    va_list args;
    va_start(args, format);
    len += vsnprintf(line + len, sizeof line - (size_t)len, format, args);
    va_end(args);
    snprintf(path, sizeof path, "%s/writes.log", folder());
    int fd = REAL(open)(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) return;
    if (REAL(write)(fd, line, (size_t)len) != len) perror("writes.log");
    REAL(close)(fd);
}

static bool device_from_name(const char *name, Device *d) {
    const char *dot = strrchr(name, '.');
    if (!dot || dot == name || (size_t)(dot - name) >= sizeof d->stem) return false;
    if (!strcmp(dot, ".mon"))
        d->kind = MONITOR;
    else if (!strcmp(dot, ".bar"))
        d->kind = LIGHT_BAR;
    else if (!strcmp(dot, ".dial"))
        d->kind = DIAL;
    else
        return false;
    snprintf(d->stem, sizeof d->stem, "%.*s", (int)(dot - name), name);
    snprintf(d->path, sizeof d->path, "%s/%s", folder(), name);
    return true;
}

static int by_stem(const void *a, const void *b) {
    return strcmp(((const Device *)a)->stem, ((const Device *)b)->stem);
}

static size_t list_devices(Device out[MAX_DEVICES]) {
    DIR *dir = REAL(opendir)(folder());
    if (!dir) return 0;
    size_t count = 0;
    for (struct dirent *e; count < MAX_DEVICES && (e = readdir(dir));)
        count += device_from_name(e->d_name, &out[count]);
    closedir(dir);
    qsort(out, count, sizeof *out, by_stem);
    return count;
}

// ---- EDID

static void edid_text(u8 *descriptor, u8 tag, const char *text) {
    memset(descriptor, 0, 18);
    descriptor[3] = tag;
    memset(descriptor + 5, ' ', 13);
    size_t len = strnlen(text, 13);
    memcpy(descriptor + 5, text, len);
    if (len < 13) descriptor[5 + len] = '\n';
}

static void make_edid(const char *text, u8 out[128]) {
    static const u8 header[8] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
    static const u8 timing[18] = {0x56, 0x5E, 0x00, 0xA0, 0xA0, 0xA0, 0x29, 0x50, 0x30,
                                  0x20, 0x35, 0x00, 0x55, 0x50, 0x21, 0x00, 0x00, 0x1A};
    char maker[8], value[64];
    memset(out, 0, 128);
    memcpy(out, header, sizeof header);
    value_of(text, "manufacturer", maker, sizeof maker, "AUS");
    unsigned id = ((unsigned)(maker[0] - '@') & 31) << 10 | ((unsigned)(maker[1] - '@') & 31) << 5
                  | ((unsigned)(maker[2] - '@') & 31);
    out[8] = (u8)(id >> 8);
    out[9] = (u8)id;
    out[16] = 1; // week and year of manufacture, EDID 1.4
    out[17] = 34;
    out[18] = 1;
    out[19] = 4;
    memcpy(out + 54, timing, sizeof timing);
    edid_text(out + 72, 0x10, "");
    edid_text(out + 90, 0x10, "");
    edid_text(out + 108, 0x10, "");
    if (value_of(text, "serial", value, sizeof value, "")) edid_text(out + 72, 0xFF, value);
    if (value_of(text, "name", value, sizeof value, "")) edid_text(out + 108, 0xFC, value);
    u8 sum = 0;
    for (int i = 0; i < 127; i++)
        sum += out[i];
    out[127] = (u8)-sum;
}

// ---- the stand-in for /sys/class

static char sys_root[600];
static const char *const SYS_CLASSES[] = {"/sys/class/drm", "/sys/class/i2c-dev",
                                          "/sys/class/hidraw", "/sys/class/power_supply"};

__attribute__((format(printf, 1, 2))) static void make_folder(const char *format, ...) {
    char path[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(path, sizeof path, format, args);
    va_end(args);
    for (char *slash = path + 1; (slash = strchr(slash, '/')); slash++) {
        *slash = 0;
        mkdir(path, 0755);
        *slash = '/';
    }
    mkdir(path, 0755);
}

static void put_file(const char *dir, const char *name, const void *data, size_t len) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    save(path, data, len);
}

static void put_line(const char *dir, const char *name, const char *text) {
    char line[256];
    put_file(dir, name, line, (size_t)snprintf(line, sizeof line, "%s\n", text));
}

static void add_monitor(const char *text) {
    char connector[64], adapter[128], fallback[64], link[8], edid_source[8], dir[900], target[64];
    long bus = number_of(text, "bus", 0);
    snprintf(fallback, sizeof fallback, "AMDGPU DM aux hw bus %ld", bus);
    value_of(text, "adapter", adapter, sizeof adapter, fallback);
    value_of(text, "connector", connector, sizeof connector, "none");
    value_of(text, "edid", edid_source, sizeof edid_source, "sysfs");
    bool is_display_port = strstr(connector, "DP") != NULL;
    value_of(text, "link", link, sizeof link, is_display_port ? "aux" : "ddc");

    snprintf(dir, sizeof dir, "%s/class/i2c-dev/i2c-%ld", sys_root, bus);
    make_folder("%s", dir);
    put_line(dir, "name", adapter);
    if (!strcmp(connector, "none")) return;

    snprintf(dir, sizeof dir, "%s/class/drm/card1-%s", sys_root, connector);
    make_folder("%s", dir);
    put_line(dir, "status", "connected");
    put_line(dir, "enabled", "enabled");
    if (!strcmp(link, "aux")) {
        make_folder("%s/i2c-%ld", dir, bus);
    } else {
        make_folder("%s/i2c/i2c-%ld", sys_root, bus);
        snprintf(target, sizeof target, "../../../i2c/i2c-%ld", bus);
        strcat(dir, "/ddc");
        if (symlink(target, dir) && errno != EEXIST) perror(dir);
        *strrchr(dir, '/') = 0;
    }
    u8 edid[128];
    make_edid(text, edid);
    put_file(dir, "edid", edid, strcmp(edid_source, "sysfs") ? 0 : sizeof edid);
}

static void add_usb_device(const char *text, DeviceKind kind) {
    char dir[900], serial[128], uevent[400];
    value_of(text, "serial", serial, sizeof serial, "");
    snprintf(dir, sizeof dir, "%s/class/hidraw/hidraw%ld/device", sys_root,
             number_of(text, "hidraw", 0));
    make_folder("%s", dir);
    int len = snprintf(
        uevent, sizeof uevent,
        "DRIVER=hid-generic\nHID_ID=0003:00000B05:%08X\nHID_NAME=ASUS %s\nHID_PHYS=usb-0000:00:14.0-3/input0\n"
        "HID_UNIQ=%s\nMODALIAS=hid:b0003g0001v00000B05p%08X\n",
        kind == DIAL ? 0x1CE0 : 0x1AC8, kind == DIAL ? "Dial" : "Light Bar", serial,
        kind == DIAL ? 0x1CE0 : 0x1AC8);
    put_file(dir, "uevent", uevent, (size_t)len);
}

static void add_power(void) {
    static char text[MAX_TEXT];
    char path[600], dir[900], value[32];
    snprintf(path, sizeof path, "%s/power", folder());
    if (!load(path, text, sizeof text)) return;
    if (value_of(text, "mains", value, sizeof value, "")) {
        snprintf(dir, sizeof dir, "%s/class/power_supply/AC0", sys_root);
        make_folder("%s", dir);
        put_line(dir, "type", "Mains");
        put_line(dir, "online", value);
    }
    if (value_of(text, "battery", value, sizeof value, "")) {
        snprintf(dir, sizeof dir, "%s/class/power_supply/BAT0", sys_root);
        make_folder("%s", dir);
        put_line(dir, "type", "Battery");
        put_line(dir, "capacity", value);
    }
}

static uint64_t hash_text(uint64_t hash, const char *text) {
    for (; *text; text++)
        hash = (hash ^ (u8)*text) * 0x100000001B3u;
    return hash;
}

// Everything the folders are made from. Values of settings are left out: they change with every
// write.
static uint64_t hash_identity(const char *text) {
    static const char *const KEYS[] = {"manufacturer", "name",  "serial",  "connector",
                                       "bus",          "link",  "adapter", "edid",
                                       "hidraw",       "mains", "battery"};
    uint64_t hash = 0xCBF29CE484222325u;
    char value[256];
    for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++) {
        hash = hash_text(hash, KEYS[i]);
        if (value_of(text, KEYS[i], value, sizeof value, "")) hash = hash_text(hash, value);
    }
    return hash;
}

// Each set of devices gets a folder of its own, so nothing is deleted under a program that is still
// looking at the last one.
static void refresh_sys(void) {
    static char text[MAX_TEXT];
    static Device devices[MAX_DEVICES];
    char path[700];
    size_t count = list_devices(devices);
    uint64_t hash = 0;
    for (size_t i = 0; i < count; i++) {
        if (load(devices[i].path, text, sizeof text)) hash = hash * 31 + hash_identity(text);
    }
    snprintf(path, sizeof path, "%s/power", folder());
    if (load(path, text, sizeof text)) hash = hash * 31 + hash_identity(text);

    snprintf(sys_root, sizeof sys_root, "%s/.sys/%016llx", folder(), (unsigned long long)hash);
    snprintf(path, sizeof path, "%s/complete", sys_root);
    if (REAL(access)(path, F_OK) == 0) return;
    for (size_t i = 0; i < sizeof SYS_CLASSES / sizeof *SYS_CLASSES; i++)
        make_folder("%s%s", sys_root, SYS_CLASSES[i] + strlen("/sys"));
    for (size_t i = 0; i < count; i++) {
        if (!load(devices[i].path, text, sizeof text)) continue;
        if (devices[i].kind == MONITOR)
            add_monitor(text);
        else
            add_usb_device(text, devices[i].kind);
    }
    add_power();
    put_file(sys_root, "complete", "", 0);
}

// The path to use instead: `path` itself unless it lies in one of the classes that are simulated.
static const char *redirect(const char *path, char out[PATH_MAX]) {
    if (!path || strncmp(path, "/sys/class/", 11) || !folder()) return path;
    for (size_t i = 0; i < sizeof SYS_CLASSES / sizeof *SYS_CLASSES; i++) {
        size_t len = strlen(SYS_CLASSES[i]);
        if (strncmp(path, SYS_CLASSES[i], len) || (path[len] && path[len] != '/')) continue;
        bool is_scan = !path[len] || !path[len + 1];
        int saved = errno;
        pthread_mutex_lock(&lock);
        if (is_scan || !*sys_root) refresh_sys();
        snprintf(out, PATH_MAX, "%s%s", sys_root, path + strlen("/sys"));
        pthread_mutex_unlock(&lock);
        errno = saved;
        return out;
    }
    return path;
}

// ---- open devices

typedef struct {
    bool used;
    int fd, peer; // peer: our end of the socket that stands for a USB device, -1 for an I2C bus
    Device device;
    int address; // chosen with I2C_SLAVE
    u8 edid_offset;
    u8 request[8];     // payload of the last DDC/CI request; its first byte is 0 when there is none
    uint64_t asked_at; // ms
    long replies;
    u8 feature; // dial: which setting HIDIOCGFEATURE returns
} Handle;
static Handle handles[MAX_HANDLES];

static uint64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

static Handle *handle_of(int fd) {
    for (int i = 0; i < MAX_HANDLES; i++) {
        if (handles[i].used && handles[i].fd == fd) return &handles[i];
    }
    return NULL;
}

static bool find_device(bool is_bus, long number, Device *out, char *text) {
    static Device devices[MAX_DEVICES];
    size_t count = list_devices(devices);
    for (size_t i = 0; i < count; i++) {
        if ((devices[i].kind == MONITOR) != is_bus || !load(devices[i].path, text, MAX_TEXT))
            continue;
        if (number_of(text, is_bus ? "bus" : "hidraw", 0) != number) continue;
        *out = devices[i];
        return true;
    }
    return false;
}

// Input reports that wait in a dial, as "input 0B 01 00 00 00" lines.
static void queue_input(const Handle *h, const char *text) {
    const char *value;
    size_t len;
    for (int i = 0; (value = line_value(text, "input", i, &len)); i++) {
        u8 report[32];
        size_t count = 0;
        for (const char *p = value; p < value + len && count < sizeof report; p += 3)
            report[count++] = (u8)strtoul(p, NULL, 16);
        send(h->peer, report, count, MSG_DONTWAIT | MSG_NOSIGNAL);
    }
}

static int open_device(bool is_bus, long number, int flags) {
    static char text[MAX_TEXT];
    Device device;
    if (!find_device(is_bus, number, &device, text) || has_fault(text, "missing", NULL))
        return errno = ENOENT, -1;
    if (has_fault(text, "denied", NULL)) return errno = EACCES, -1;
    Handle *h = NULL;
    for (int i = 0; i < MAX_HANDLES && !h; i++)
        h = handles[i].used ? NULL : &handles[i];
    if (!h) return errno = EMFILE, -1;

    *h = (Handle){.device = device, .peer = -1, .address = -1};
    if (is_bus) {
        h->fd = REAL(open)("/dev/null", O_RDWR | (flags & O_CLOEXEC));
    } else {
        int pair[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair)) return -1;
        h->fd = pair[0];
        h->peer = pair[1];
        if (flags & O_NONBLOCK) fcntl(h->fd, F_SETFL, O_NONBLOCK);
        queue_input(h, text);
    }
    h->used = h->fd >= 0;
    return h->fd;
}

// -2 when the path is no simulated device.
static int open_if_device(const char *path, int flags) {
    bool is_bus = path && !strncmp(path, "/dev/i2c-", 9);
    if (!is_bus && (!path || strncmp(path, "/dev/hidraw", 11))) return -2;
    if (!folder()) return -2;
    char *end;
    long number = strtol(path + (is_bus ? 9 : 11), &end, 10);
    if (*end) return -2;
    pthread_mutex_lock(&lock);
    int fd = open_device(is_bus, number, flags);
    pthread_mutex_unlock(&lock);
    return fd;
}

// ---- the I2C bus

static u8 checksum(u8 seed, const u8 *bytes, size_t len) {
    for (size_t i = 0; i < len; i++)
        seed ^= bytes[i];
    return seed;
}

static void set_vcp(const Device *d, const char *text, u8 code, unsigned value) {
    unsigned current, max;
    size_t len;
    char line[32];
    log_write(d, "%02X %u\n", code, value);
    const char *old = find_vcp(text, code, &len, &current, &max);
    if (!old || current == value) return;
    snprintf(line, sizeof line, value > 255 ? "0x%04X %u" : "%u %u", value, max);
    replace(d, text, old, len, line);
}

static ssize_t bus_write(Handle *h, int address, const u8 *bytes, size_t len, const char *text) {
    bool is_silent = has_fault(text, "off", NULL)
                     || (address == DDC && has_fault(text, "no-reply", NULL));
    if (is_silent || (address != DDC && address != EDID)) return errno = EREMOTEIO, -1;
    if (address == EDID) {
        if (len) h->edid_offset = bytes[0];
        return (ssize_t)len;
    }
    // A packet that is cut off or fails its checksum is not a request, and a monitor does not say
    // so.
    h->request[0] = 0;
    size_t payload_len = len > 1 ? bytes[1] & 0x7F : 0;
    bool is_packet = len >= 4 && bytes[0] == HOST && payload_len + 3 == len
                     && payload_len < sizeof h->request;
    if (!is_packet || checksum(0x6E, bytes, len) != 0) return (ssize_t)len;
    const u8 *payload = bytes + 2;
    if (payload[0] == 0x03 && payload_len == 4) {
        set_vcp(&h->device, text, payload[1], (unsigned)payload[2] << 8 | payload[3]);
        return (ssize_t)len;
    }
    memcpy(h->request, payload, payload_len);
    h->asked_at = now_ms();
    return (ssize_t)len;
}

static size_t vcp_reply(const char *text, u8 code, u8 *out) {
    unsigned current = 0, max = 0;
    size_t len;
    bool is_known = find_vcp(text, code, &len, &current, &max) != NULL;
    const u8 payload[8] = {0x02,    is_known ? 0 : 1,   code,       0, (u8)(max >> 8),
                           (u8)max, (u8)(current >> 8), (u8)current};
    memcpy(out, payload, sizeof payload);
    return sizeof payload;
}

// At most 32 characters at a time. An empty piece says that the string is complete.
static size_t caps_reply(const char *text, u8 offset_high, u8 offset_low, u8 *out) {
    size_t len, offset = (size_t)offset_high << 8 | offset_low;
    const char *caps = line_value(text, "caps", 0, &len);
    if (!caps) return 0;
    size_t piece = offset >= len ? 0 : len - offset > 32 ? 32 : len - offset;
    out[0] = 0xE3;
    out[1] = offset_high;
    out[2] = offset_low;
    memcpy(out + 3, caps + offset, piece);
    return 3 + piece;
}

// Every nth reply, when the file asks for it.
static bool is_turn(const Handle *h, const char *text, const char *fault) {
    long n;
    return has_fault(text, fault, &n) && n > 0 && h->replies % n == 0;
}

static size_t ddc_reply(Handle *h, const char *text, u8 *out) {
    size_t len = 0;
    long wait;
    h->replies++;
    bool is_early = has_fault(text, "not-ready", &wait) && now_ms() < h->asked_at + (uint64_t)wait;
    if (!is_early && !is_turn(h, text, "empty-reply")) {
        if (h->request[0] == 0x01) len = vcp_reply(text, h->request[1], out + 2);
        if (h->request[0] == 0xF3) len = caps_reply(text, h->request[1], h->request[2], out + 2);
    }
    if (!is_early) h->request[0] = 0;
    out[0] = DDC << 1;
    out[1] = (u8)(0x80 | len);
    out[len + 2] = checksum(0x50, out, len + 2);
    if (is_turn(h, text, "bad-checksum")) out[len + 2] ^= 0x5A;
    return len + 3;
}

static ssize_t bus_read(Handle *h, int address, u8 *out, size_t len, const char *text) {
    u8 reply[256] = {0};
    bool is_silent = has_fault(text, "off", NULL)
                     || (address == DDC && has_fault(text, "no-reply", NULL));
    if (is_silent || (address != DDC && address != EDID)) return errno = EREMOTEIO, -1;
    size_t reply_len;
    if (address == EDID) {
        char source[8];
        value_of(text, "edid", source, sizeof source, "sysfs");
        if (!strcmp(source, "none")) return errno = EREMOTEIO, -1;
        u8 edid[128];
        make_edid(text, edid);
        reply_len = 128;
        for (size_t i = 0; i < reply_len; i++)
            reply[i] = edid[(h->edid_offset + i) % sizeof edid];
        h->edid_offset = (u8)(h->edid_offset + len);
    } else {
        reply_len = ddc_reply(h, text, reply);
    }
    for (size_t i = 0; i < len; i++)
        out[i] = i < reply_len ? reply[i] : 0;
    return (ssize_t)len;
}

// "fault slow MS": the monitor holds the bus for that long before it answers.
static void wait_if_slow(int fd) {
    static char text[MAX_TEXT];
    long ms = 0;
    pthread_mutex_lock(&lock);
    Handle *h = handle_of(fd);
    if (!h || !load(h->device.path, text, sizeof text) || !has_fault(text, "slow", &ms)) ms = 0;
    pthread_mutex_unlock(&lock);
    if (ms > 0) REAL(nanosleep)(&(struct timespec){ms / 1000, ms % 1000 * 1000000}, NULL);
}

static int bus_ioctl(Handle *h, unsigned long request, void *arg, const char *text) {
    if (request == I2C_SLAVE && has_fault(text, "busy", NULL)) return errno = EBUSY, -1;
    if (request == I2C_SLAVE || request == I2C_SLAVE_FORCE) {
        h->address = (int)(uintptr_t)arg;
        return 0;
    }
    if (request == I2C_FUNCS) {
        *(unsigned long *)arg = I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL;
        return 0;
    }
    if (request != I2C_RDWR) return errno = ENOTTY, -1;
    const struct i2c_rdwr_ioctl_data *transfer = arg;
    for (unsigned i = 0; i < transfer->nmsgs; i++) {
        struct i2c_msg *m = &transfer->msgs[i];
        ssize_t n = m->flags & I2C_M_RD ? bus_read(h, m->addr, m->buf, m->len, text)
                                        : bus_write(h, m->addr, m->buf, m->len, text);
        if (n < 0) return -1;
    }
    return (int)transfer->nmsgs;
}

// ---- USB devices

enum { BAR_REPORT = 65, DIAL_REPORT = 32 };

static void bar_reply(const Handle *h, const char *text, u8 command, u8 part) {
    u8 reply[BAR_REPORT] = {0xEC, command};
    char value[64];
    unsigned a = 0, b = 0, c = 0, effect = 0;
    switch (command) {
    case 0x02 | 0x80:
    case 0x08 | 0x80:
        value_of(text, command == 0x82 ? "firmware" : "model", value, sizeof value, "");
        memcpy(reply + 2, value, strnlen(value, BAR_REPORT - 3));
        break;
    case 0x42 | 0x80: reply[2] = number_of(text, "overpower", 0) != 0; break;
    case 0x31 | 0x80:
        value_of(text, part ? "white" : "rgb", value, sizeof value, "0 0 0 0");
        if (part)
            sscanf(value, "%u %u", &a, &b);
        else
            sscanf(value, "%u %u %u %u", &effect, &a, &b, &c);
        reply[10] = (u8)a;
        reply[11] = (u8)b;
        reply[12] = (u8)c;
        break;
    case 0x32 | 0x80:
        value_of(text, "rgb", value, sizeof value, "0");
        reply[6] = (u8)strtoul(value, NULL, 10);
        break;
    default: return;
    }
    send(h->peer, reply, sizeof reply, MSG_DONTWAIT | MSG_NOSIGNAL);
}

static ssize_t bar_write(const Handle *h, const u8 *r, size_t len, const char *text) {
    if (len < 12 || r[0] != 0xEC) return (ssize_t)len;
    if (r[1] != 0x35) {
        if (!has_fault(text, "no-reply", NULL)) bar_reply(h, text, r[1], r[2]);
        return (ssize_t)len;
    }
    char value[64];
    log_write(&h->device, "%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X %02X\n", r[1], r[2],
              r[3], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11]);
    if (r[2] == 1) {
        snprintf(value, sizeof value, "%u %u", r[9], r[10]);
        replace_line(&h->device, "white", value);
    } else {
        bool is_off = !(r[9] | r[10] | r[11]);
        snprintf(value, sizeof value, "%u %u %u %u", is_off ? 0 : r[5], r[9], r[10], r[11]);
        replace_line(&h->device, "rgb", value);
    }
    return (ssize_t)len;
}

enum {
    DIAL_SET = 0xC0,
    DIAL_GET = 0xC1,
    DIAL_UUID = 1,
    DIAL_FIRMWARE,
    DIAL_MODE,
    DIAL_VIBRATION = 5
};

static int dial_set_feature(Handle *h, const u8 *r, size_t len) {
    if (len < 5) return errno = EINVAL, -1;
    if (r[1] == DIAL_GET) h->feature = r[2];
    if (r[1] != DIAL_SET) return (int)len;
    char value[8];
    snprintf(value, sizeof value, "%u", r[3]);
    log_write(&h->device, "%02X %02X\n", r[2], r[3]);
    if (r[2] == DIAL_MODE) replace_line(&h->device, "mode", value);
    if (r[2] == DIAL_VIBRATION) replace_line(&h->device, "vibration", value);
    return (int)len;
}

static int dial_get_feature(const Handle *h, u8 *out, size_t len, const char *text) {
    u8 reply[DIAL_REPORT] = {0x0A, DIAL_GET, h->feature};
    char value[64];
    if (h->feature == DIAL_MODE) reply[3] = (u8)number_of(text, "mode", 3);
    if (h->feature == DIAL_VIBRATION) reply[3] = (u8)number_of(text, "vibration", 0);
    if (h->feature == DIAL_FIRMWARE) {
        value_of(text, "firmware", value, sizeof value, "");
        memcpy(reply + 3, value, strnlen(value, 13));
    }
    if (h->feature == DIAL_UUID) {
        value_of(text, "uuid", value, sizeof value, "0000000000000000");
        for (int i = 0; i < 8 && value[2 * i] && value[2 * i + 1]; i++)
            reply[3 + i] = (u8)strtoul((char[]){value[2 * i], value[2 * i + 1], 0}, NULL, 16);
    }
    memcpy(out, reply, len < sizeof reply ? len : sizeof reply);
    return (int)(len < sizeof reply ? len : sizeof reply);
}

static int usb_ioctl(Handle *h, unsigned long request, void *arg, const char *text) {
    if (has_fault(text, "no-reply", NULL)) return errno = EPIPE, -1;
    size_t len = _IOC_SIZE(request);
    if (h->device.kind == DIAL && request == HIDIOCSFEATURE(len))
        return dial_set_feature(h, arg, len);
    if (h->device.kind == DIAL && request == HIDIOCGFEATURE(len))
        return dial_get_feature(h, arg, len, text);
    return errno = EINVAL, -1;
}

// ---- replaced functions

// These run for every file a program touches, so the common case leaves as early as it can.
static char packet_text[MAX_TEXT];

ssize_t write(int fd, const void *bytes, size_t len) {
    pthread_mutex_lock(&lock);
    Handle *h = handle_of(fd);
    ssize_t n = -1;
    if (h && load(h->device.path, packet_text, sizeof packet_text)) {
        if (h->device.kind == MONITOR)
            n = bus_write(h, h->address, bytes, len, packet_text);
        else if (h->device.kind == LIGHT_BAR)
            n = bar_write(h, bytes, len, packet_text);
        else
            n = (ssize_t)len;
    }
    pthread_mutex_unlock(&lock);
    return h ? n : REAL(write)(fd, bytes, len);
}

ssize_t read(int fd, void *out, size_t len) {
    wait_if_slow(fd);
    pthread_mutex_lock(&lock);
    Handle *h = handle_of(fd);
    bool is_bus = h && h->device.kind == MONITOR;
    ssize_t n = is_bus && load(h->device.path, packet_text, sizeof packet_text)
                    ? bus_read(h, h->address, out, len, packet_text)
                    : -1;
    pthread_mutex_unlock(&lock);
    return is_bus ? n : REAL(read)(fd, out, len);
}

int ioctl(int fd, unsigned long request, ...) {
    va_list args;
    va_start(args, request);
    void *arg = va_arg(args, void *);
    va_end(args);
    pthread_mutex_lock(&lock);
    Handle *h = handle_of(fd);
    int result = -1;
    if (h && load(h->device.path, packet_text, sizeof packet_text)) {
        result = h->device.kind == MONITOR ? bus_ioctl(h, request, arg, packet_text)
                                           : usb_ioctl(h, request, arg, packet_text);
    }
    pthread_mutex_unlock(&lock);
    return h ? result : REAL(ioctl)(fd, request, arg);
}

int close(int fd) {
    pthread_mutex_lock(&lock);
    Handle *h = handle_of(fd);
    if (h) {
        h->used = false;
        if (h->peer >= 0) REAL(close)(h->peer);
    }
    pthread_mutex_unlock(&lock);
    return REAL(close)(fd);
}

static int open_any(int (*real)(const char *, int, ...), const char *path, int flags, mode_t mode) {
    char other[PATH_MAX];
    int fd = open_if_device(path, flags);
    return fd == -2 ? real(redirect(path, other), flags, mode) : fd;
}

static int open_any_at(int (*real)(int, const char *, int, ...), int dir, const char *path,
                       int flags, mode_t mode) {
    char other[PATH_MAX];
    int fd = open_if_device(path, flags);
    return fd == -2 ? real(dir, redirect(path, other), flags, mode) : fd;
}

#define MODE_ARGUMENT                      \
    mode_t mode = 0;                       \
    if (flags & (O_CREAT | __O_TMPFILE)) { \
        va_list args;                      \
        va_start(args, flags);             \
        mode = va_arg(args, mode_t);       \
        va_end(args);                      \
    }

int open(const char *path, int flags, ...) {
    MODE_ARGUMENT
    return open_any(REAL(open), path, flags, mode);
}
int open64(const char *path, int flags, ...) {
    MODE_ARGUMENT
    return open_any(REAL(open64), path, flags, mode);
}
int openat(int dir, const char *path, int flags, ...) {
    MODE_ARGUMENT
    return open_any_at(REAL(openat), dir, path, flags, mode);
}
int openat64(int dir, const char *path, int flags, ...) {
    MODE_ARGUMENT
    return open_any_at(REAL(openat64), dir, path, flags, mode);
}

static bool skips_waiting(void) {
    const char *setting = getenv("FAKE_NO_WAIT");
    return setting && *setting;
}

int nanosleep(const struct timespec *time, struct timespec *left) {
    return skips_waiting() ? 0 : REAL(nanosleep)(time, left);
}

int clock_nanosleep(clockid_t clock, int flags, const struct timespec *time,
                    struct timespec *left) {
    return skips_waiting() ? 0 : REAL(clock_nanosleep)(clock, flags, time, left);
}

int usleep(useconds_t time) {
    return skips_waiting() ? 0 : REAL(usleep)(time);
}

// The rest only need the path changed. `restrict` and the like are left to the header.
#define REDIRECTED(type, name, parameters, call) \
    type name parameters {                       \
        char other[PATH_MAX];                    \
        path = redirect(path, other);            \
        return REAL(name) call;                  \
    }
REDIRECTED(FILE *, fopen, (const char *restrict path, const char *restrict mode), (path, mode))
REDIRECTED(FILE *, fopen64, (const char *restrict path, const char *restrict mode), (path, mode))
REDIRECTED(DIR *, opendir, (const char *path), (path))
REDIRECTED(int, access, (const char *path, int mode), (path, mode))
REDIRECTED(char *, realpath, (const char *restrict path, char *restrict out), (path, out))
REDIRECTED(ssize_t, readlink, (const char *restrict path, char *restrict out, size_t len),
           (path, out, len))
REDIRECTED(int, stat, (const char *restrict path, struct stat *restrict out), (path, out))
REDIRECTED(int, stat64, (const char *restrict path, struct stat64 *restrict out), (path, out))
REDIRECTED(int, lstat, (const char *restrict path, struct stat *restrict out), (path, out))
REDIRECTED(int, lstat64, (const char *restrict path, struct stat64 *restrict out), (path, out))
REDIRECTED(int, statx,
           (int dir, const char *restrict path, int flags, unsigned mask,
            struct statx *restrict out),
           (dir, path, flags, mask, out))
REDIRECTED(int, scandir,
           (const char *restrict path, struct dirent ***restrict out,
            int (*keep)(const struct dirent *),
            int (*order)(const struct dirent **, const struct dirent **)),
           (path, out, keep, order))
