// The socket to a message bus: finding it, signing in, and bytes in and out.
#include "dbus.h"
#include "base/buf.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

// ---- bytes

bool dbus_send_bytes(DBus *b, const void *data, size_t len) {
    const u8 *p = data;
    while (len && !b->failed) {
        ssize_t n = send(b->fd, p, len, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            b->failed = true;
            break;
        }
        p += n;
        len -= (size_t)n;
    }
    return !b->failed;
}

bool dbus_receive_bytes(DBus *b, size_t wanted, int timeout_ms) {
    enum { USUAL_READ = 4096 };
    if (b->failed) return false;
    struct pollfd p = {.fd = b->fd, .events = POLLIN};
    if (timeout_ms && poll(&p, 1, timeout_ms) <= 0) return false;
    size_t room = MAX(wanted, (size_t)USUAL_READ);
    ssize_t n = recv(b->fd, bytes_room(&b->in, room), room, MSG_DONTWAIT);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) b->failed = true;
    if (n <= 0) return false;
    b->in.end += (size_t)n;
    return true;
}

// ---- finding it

// An "abstract" name is no file; it starts with a NUL instead.
static bool connect_to(DBus *b, const char *name, bool abstract) {
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    size_t len = strlen(name);
    if (!len || len + 1 >= sizeof address.sun_path) return false;
    memcpy(address.sun_path + abstract, name, len);
    b->fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (b->fd < 0) return false;
    socklen_t size = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + abstract + len);
    if (connect(b->fd, (struct sockaddr *)&address, size) == 0) return true;
    close(b->fd);
    b->fd = -1;
    return false;
}

char *percent_decode(Arena *a, const char *s) {
    Buf out = {.arena = a};
    for (; *s; s++) {
        int high = *s == '%' ? hex_digit(s[1]) : -1;
        int low = high >= 0 ? hex_digit(s[2]) : -1;
        if (low < 0) {
            buf_putc(&out, *s);
            continue;
        }
        buf_putc(&out, (char)(high << 4 | low));
        s += 2;
    }
    return buf_str(&out);
}

static bool connect_to_option(DBus *b, Arena *a, const char *option) {
    static const char PATH[] = "path=", ABSTRACT[] = "abstract=";
    if (str_starts(option, PATH))
        return connect_to(b, percent_decode(a, option + strlen(PATH)), false);
    if (str_starts(option, ABSTRACT))
        return connect_to(b, percent_decode(a, option + strlen(ABSTRACT)), true);
    return false;
}

// Addresses read "unix:path=/run/user/1000/bus,guid=...", and several are parted by semicolons.
static bool connect_to_address(DBus *b, Arena *a, const char *address) {
    static const char UNIX[] = "unix:";
    StrList addresses = str_split(a, address, ';');
    for (size_t i = 0; i < addresses.len; i++) {
        if (!str_starts(addresses.at[i], UNIX)) continue;
        StrList options = str_split(a, addresses.at[i] + strlen(UNIX), ',');
        for (size_t k = 0; k < options.len; k++)
            if (connect_to_option(b, a, options.at[k])) return true;
    }
    return false;
}

// ---- signing in

enum { SIGN_IN_TIMEOUT_MS = 2000 };

// The bus knows who we are from the socket itself; we only have to name our user id, in hex of its
// decimal digits.
static bool authenticate(DBus *b, Err *err) {
    char uid[16], hex[2 * sizeof uid + 1] = "", hello[64];
    snprintf(uid, sizeof uid, "%u", (unsigned)getuid());
    for (size_t i = 0; uid[i]; i++)
        snprintf(hex + 2 * i, 3, "%02x", uid[i]);
    // The first byte of a connection has to be a NUL.
    hello[0] = 0;
    int len = 1 + snprintf(hello + 1, sizeof hello - 1, "AUTH EXTERNAL %s\r\n", hex);
    if (!dbus_send_bytes(b, hello, (size_t)len)) return fail(err, "The D-Bus connection is closed");
    while (!bytes_len(&b->in) || !memchr(b->in.at, '\n', bytes_len(&b->in)))
        if (!dbus_receive_bytes(b, 1, SIGN_IN_TIMEOUT_MS))
            return fail(err, "The D-Bus daemon did not answer");
    if (bytes_len(&b->in) < 2 || memcmp(b->in.at, "OK", 2))
        return fail(err, "The D-Bus daemon refused us");
    bytes_clear(&b->in);
    static const char BEGIN[] = "BEGIN\r\n";
    return dbus_send_bytes(b, BEGIN, strlen(BEGIN)) || fail(err, "The D-Bus connection is closed");
}

// The first call: the bus answers with our name.
static bool say_hello(DBus *b, Err *err) {
    DBusMessage answer;
    dbus_begin_call(b, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "Hello", "");
    if (!dbus_call(b, SIGN_IN_TIMEOUT_MS, &answer, err)) return false;
    BusReader r = dbus_body(&answer);
    copy_text(b->name, sizeof b->name, read_text_value(&r));
    return true;
}

// `usual` is the path of the socket where no address is set. Either may be NULL.
static bool open_bus(DBus *b, Arena *a, const char *address, const char *usual, Err *err) {
    *b = (DBus){.fd = -1};
    bool connected = (address && connect_to_address(b, a, address))
                     || (usual && connect_to(b, usual, false));
    if (!connected) return fail(err, "No D-Bus daemon");
    // A bus that is stuck must not freeze the window for ever.
    struct timeval limit = {.tv_sec = 2};
    setsockopt(b->fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    if (authenticate(b, err) && say_hello(b, err)) return true;
    dbus_close(b);
    return false;
}

bool dbus_open_session(DBus *b, Err *err) {
    Arena a = {0};
    const char *address = env_get(&a, "DBUS_SESSION_BUS_ADDRESS");
    const char *folder = env_get(&a, "XDG_RUNTIME_DIR");
    bool ok = open_bus(b, &a, address, folder ? path_join(&a, folder, "bus") : NULL, err);
    arena_release(&a);
    return ok;
}

bool dbus_open_system(DBus *b, Err *err) {
    Arena a = {0};
    const char *address = env_get(&a, "DBUS_SYSTEM_BUS_ADDRESS");
    bool ok = open_bus(b, &a, address, "/run/dbus/system_bus_socket", err);
    arena_release(&a);
    return ok;
}

void dbus_close(DBus *b) {
    if (b->fd >= 0) close(b->fd);
    bytes_free(&b->out);
    bytes_free(&b->header);
    bytes_free(&b->in);
    bytes_free(&b->held);
    bytes_free(&b->current);
    *b = (DBus){.fd = -1};
}
