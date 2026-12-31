// The socket to the compositor: messages of 32-bit words, with descriptors alongside.
#include "wayland.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

// There is one compositor, and everything that we know about it is in here.
Wayland wayland;

int wayland_socket(void) {
    return wayland.connection.state == CONNECTION_CLOSED ? -1 : wayland.connection.fd;
}

bool wayland_gone(void) {
    return wayland.connection.state != CONNECTION_OPEN;
}

static void hang_up(void) {
    wayland.connection.state = CONNECTION_HUNG_UP;
}

// ---- objects

u32 new_object(WaylandInterface interface) {
    WaylandConnection *c = &wayland.connection;
    u32 id = c->unused_count ? c->unused[--c->unused_count] : (u32)c->object_count++;
    c->interfaces = grown_list(c->interfaces, &c->object_room, c->object_count,
                               sizeof *c->interfaces);
    c->interfaces[id] = (u8)interface;
    return id;
}

// Descriptors arrive in one queue for all events, so objects whose events bring some are never
// forgotten: the event has to be read.
void forget_object(u32 object) {
    WaylandConnection *c = &wayland.connection;
    if (object >= c->object_count) return;
    u8 interface = c->interfaces[object];
    if (interface != WL_DATA_SOURCE && interface != WL_KEYBOARD) c->interfaces[object] = NO_OBJECT;
}

static void number_is_free(u32 id) {
    WaylandConnection *c = &wayland.connection;
    if (id >= c->object_count) return;
    c->interfaces[id] = NO_OBJECT;
    c->unused = grown_list(c->unused, &c->unused_room, c->unused_count + 1, sizeof *c->unused);
    c->unused[c->unused_count++] = id;
}

// ---- sending

static bool wait_for_socket(short events, int timeout_ms) {
    struct pollfd p = {.fd = wayland.connection.fd, .events = events};
    int n;
    do
        n = poll(&p, 1, timeout_ms);
    while (n < 0 && errno == EINTR);
    return n > 0;
}

static void close_sent_fds(void) {
    WaylandConnection *c = &wayland.connection;
    while (c->out_fd_count)
        close(c->out_fds[--c->out_fd_count]);
}

// Sends from `at` on, with all descriptors that wait. Returns what sendmsg() does.
static ssize_t send_rest(size_t at) {
    WaylandConnection *c = &wayland.connection;
    union {
        char bytes[CMSG_SPACE(sizeof c->out_fds)];
        struct cmsghdr align;
    } control = {{0}};
    struct iovec part = {c->out + at, c->out_len - at};
    struct msghdr m = {.msg_iov = &part, .msg_iovlen = 1};
    size_t fd_bytes = c->out_fd_count * sizeof(int);
    if (fd_bytes) {
        m.msg_control = control.bytes;
        m.msg_controllen = CMSG_SPACE(fd_bytes);
        struct cmsghdr *header = CMSG_FIRSTHDR(&m);
        *header = (struct cmsghdr){
            .cmsg_level = SOL_SOCKET, .cmsg_type = SCM_RIGHTS, .cmsg_len = CMSG_LEN(fd_bytes)};
        memcpy(CMSG_DATA(header), c->out_fds, fd_bytes);
    }
    return sendmsg(c->fd, &m, MSG_NOSIGNAL | MSG_DONTWAIT);
}

void wayland_flush(void) {
    enum { PATIENCE_MS = 5000 };
    WaylandConnection *c = &wayland.connection;
    for (size_t at = 0; at < c->out_len && c->state == CONNECTION_OPEN;) {
        ssize_t n = send_rest(at);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN && wait_for_socket(POLLOUT, PATIENCE_MS)) continue;
        if (n <= 0) {
            hang_up();
            break;
        }
        at += (size_t)n;
        close_sent_fds();
    }
    close_sent_fds();
    c->out_len = 0;
}

void request_begin(u32 object, u32 opcode) {
    enum { LONGEST = 4096 }; // compositors refuse longer messages
    WaylandConnection *c = &wayland.connection;
    if (sizeof c->out - c->out_len < LONGEST || c->out_fd_count == COUNT(c->out_fds))
        wayland_flush();
    c->message = c->out_len;
    request_put(object);
    request_put(opcode);
}

void request_put(u32 word) {
    WaylandConnection *c = &wayland.connection;
    memcpy(c->out + c->out_len, &word, sizeof word);
    c->out_len += sizeof word;
}

void request_put_string(const char *s) {
    enum { MOST = 2000 };
    WaylandConnection *c = &wayland.connection;
    size_t len = strnlen(s, MOST);
    // Not cut in the middle of a character.
    if (len == MOST)
        while (len && ((u8)s[len] & 0xC0) == 0x80)
            len--;
    size_t room = padded(len + 1);
    request_put((u32)len + 1);
    memset(c->out + c->out_len, 0, room);
    memcpy(c->out + c->out_len, s, len);
    c->out_len += room;
}

void request_put_fd(int fd) {
    WaylandConnection *c = &wayland.connection;
    int copy = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (copy >= 0)
        c->out_fds[c->out_fd_count++] = copy;
    else
        hang_up();
}

// The size goes next to the opcode.
void request_end(void) {
    WaylandConnection *c = &wayland.connection;
    u8 *second_word = c->out + c->message + 4;
    u32 word = get32(second_word) | (u32)(c->out_len - c->message) << 16;
    memcpy(second_word, &word, sizeof word);
}

void request_words(u32 object, u32 opcode, const u32 *words, size_t count) {
    request_begin(object, opcode);
    for (size_t i = 0; i < count; i++)
        request_put(words[i]);
    request_end();
}

// ---- receiving

static void take_fds(struct msghdr *m) {
    WaylandConnection *c = &wayland.connection;
    for (struct cmsghdr *h = CMSG_FIRSTHDR(m); h; h = CMSG_NXTHDR(m, h)) {
        if (h->cmsg_level != SOL_SOCKET || h->cmsg_type != SCM_RIGHTS) continue;
        size_t count = (h->cmsg_len - CMSG_LEN(0)) / sizeof(int);
        for (size_t i = 0; i < count; i++) {
            int fd;
            memcpy(&fd, CMSG_DATA(h) + i * sizeof fd, sizeof fd);
            if (c->in_fd_count < COUNT(c->in_fds))
                c->in_fds[c->in_fd_count++] = fd;
            else
                close(fd);
        }
    }
}

// Reads what has arrived, without waiting. False when that was nothing.
static bool receive(void) {
    WaylandConnection *c = &wayland.connection;
    if (c->in_start) memmove(c->in, c->in + c->in_start, c->in_end - c->in_start);
    c->in_end -= c->in_start;
    c->in_start = 0;
    union {
        char bytes[CMSG_SPACE(WAYLAND_FDS_AT_ONCE * sizeof(int))];
        struct cmsghdr align;
    } control;
    struct iovec part = {c->in + c->in_end, sizeof c->in - c->in_end};
    struct msghdr m = {.msg_iov = &part,
                       .msg_iovlen = 1,
                       .msg_control = control.bytes,
                       .msg_controllen = sizeof control.bytes};
    ssize_t n = recvmsg(c->fd, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) hang_up();
    if (n <= 0) return false;
    take_fds(&m);
    c->in_end += (size_t)n;
    return true;
}

// Which interface an event's object has. The only objects made by the compositor that we know of
// are clipboard offers.
static WaylandInterface interface_of(u32 object) {
    enum { MADE_BY_COMPOSITOR = 0xFF000000 };
    const WaylandConnection *c = &wayland.connection;
    if (object >= MADE_BY_COMPOSITOR) return WL_DATA_OFFER;
    return object < c->object_count ? (WaylandInterface)c->interfaces[object] : NO_OBJECT;
}

// Takes one whole event out of the input, reading more if needed.
static bool take_event(WaylandEvent *e) {
    enum { HEADER = 8 };
    WaylandConnection *c = &wayland.connection;
    while (c->state == CONNECTION_OPEN) {
        const u8 *p = c->in + c->in_start;
        size_t have = c->in_end - c->in_start, size = HEADER;
        if (have >= HEADER) {
            size = get32(p + 4) >> 16;
            if (size < HEADER || size % 4) {
                hang_up();
                return false;
            }
        }
        if (have >= size) {
            *e = (WaylandEvent){.object = get32(p),
                                .opcode = get32(p + 4) & 0xFFFF,
                                .interface = interface_of(get32(p)),
                                .at = p + HEADER,
                                .end = p + size};
            c->in_start += size;
            return true;
        }
        if (!receive()) return false;
    }
    return false;
}

static void display_event(WaylandEvent *e) {
    if (e->opcode == WL_DISPLAY_DELETE_ID) number_is_free(event_uint(e));
    if (e->opcode != WL_DISPLAY_ERROR) return;
    u32 object = event_uint(e), code = event_uint(e);
    fprintf(stderr, "asusdisplay: the Wayland compositor reports error %u for object %u: %s\n",
            code, object, event_string(e));
    hang_up();
}

bool event_next(WaylandEvent *e) {
    while (take_event(e)) {
        if (e->interface == WL_DISPLAY)
            display_event(e);
        else if (e->interface != NO_OBJECT)
            return true;
    }
    return false;
}

bool connection_wait(int timeout_ms) {
    wayland_flush();
    return !wayland_gone() && wait_for_socket(POLLIN, timeout_ms);
}

// The next `n` bytes of an event's arguments. Once it is too short, it stays so.
static const u8 *take(WaylandEvent *e, size_t n) {
    const u8 *p = e->at;
    if ((size_t)(e->end - p) < n) {
        e->at = e->end;
        return NULL;
    }
    e->at += n;
    return p;
}

u32 event_uint(WaylandEvent *e) {
    const u8 *p = take(e, 4);
    return p ? get32(p) : 0;
}

Bytes event_array(WaylandEvent *e) {
    size_t len = event_uint(e);
    const u8 *p = take(e, padded(len));
    return p ? (Bytes){(u8 *)p, len} : (Bytes){0};
}

const char *event_string(WaylandEvent *e) {
    Bytes b = event_array(e);
    return b.len && !b.ptr[b.len - 1] ? (const char *)b.ptr : "";
}

int event_take_fd(void) {
    WaylandConnection *c = &wayland.connection;
    if (!c->in_fd_count) return -1;
    int fd = c->in_fds[0];
    c->in_fd_count--;
    memmove(c->in_fds, c->in_fds + 1, c->in_fd_count * sizeof fd);
    return fd;
}

// ---- connecting

// -1 when nobody listens there.
static int connect_to(const char *path) {
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    if (strlen(path) >= sizeof address.sun_path) return -1;
    copy_text(address.sun_path, sizeof address.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    if (connect(fd, (struct sockaddr *)&address, sizeof address) == 0) return fd;
    close(fd);
    return -1;
}

// NULL when the environment doesn't say.
static const char *socket_path(Arena *a) {
    const char *name = env_get(a, "WAYLAND_DISPLAY"), *folder = env_get(a, "XDG_RUNTIME_DIR");
    if (name && name[0] == '/') return name;
    return name && folder ? path_join(a, folder, name) : NULL;
}

bool connection_open(Err *err) {
    WaylandConnection *c = &wayland.connection;
    Arena a = {0};
    const char *path = socket_path(&a);
    c->fd = path ? connect_to(path) : -1;
    if (c->fd < 0)
        fail(err, "Cannot connect to the Wayland compositor at %s", path ? path : "(no address)");
    arena_release(&a);
    if (c->fd < 0) return false;
    c->state = CONNECTION_OPEN;
    c->object_count = 0;
    // Number 0 stands for no object.
    new_object(NO_OBJECT);
    new_object(WL_DISPLAY);
    return true;
}

void connection_close(void) {
    WaylandConnection *c = &wayland.connection;
    if (c->state == CONNECTION_CLOSED) return;
    wayland_flush();
    close(c->fd);
    for (size_t i = 0; i < c->in_fd_count; i++)
        close(c->in_fds[i]);
    free(c->interfaces);
    free(c->unused);
    c->interfaces = NULL;
    c->unused = NULL;
    c->object_count = c->object_room = c->unused_count = c->unused_room = 0;
    c->in_start = c->in_end = c->in_fd_count = c->out_len = 0;
    c->state = CONNECTION_CLOSED;
}
