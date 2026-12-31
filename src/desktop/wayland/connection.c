// The Wayland wire protocol: messages of 32-bit words, with descriptors alongside.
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

enum {
    OUT_SIZE = 64 * 1024,
    IN_SIZE = 128 * 1024,
    MAX_FDS = 28,
    MAX_OBJECTS = 1 << 16,
    SERVER_IDS = 0xFF000000
};

static struct {
    int fd;
    bool dead;
    u8 out[OUT_SIZE];
    size_t out_len, message; // where the message being written starts
    int out_fds[MAX_FDS];
    size_t out_fd_count;
    u8 in[IN_SIZE];
    size_t in_start, in_end;
    int in_fds[MAX_FDS * 4];
    size_t in_fd_count;
    u8 *kinds; // WlKind of every object number of ours
    size_t object_count, object_cap;
    u32 *unused; // numbers that the compositor has given back
    size_t unused_count, unused_cap;
} c = {.fd = -1, .dead = true};

int wl_fd(void) {
    return c.fd;
}
bool wl_gone(void) {
    return c.dead;
}

// ---- objects

static void *grown(void *ptr, size_t *cap, size_t needed, size_t item) {
    if (needed <= *cap) return ptr;
    *cap = MAX(needed, *cap * 2 + 64);
    ptr = realloc(ptr, *cap * item);
    if (ptr) return ptr;
    fputs("asusdisplay: out of memory\n", stderr);
    abort();
}

u32 wl_new(WlKind kind) {
    u32 id = c.unused_count ? c.unused[--c.unused_count] : (u32)c.object_count++;
    c.kinds = grown(c.kinds, &c.object_cap, c.object_count, sizeof *c.kinds);
    c.kinds[id] = (u8)kind;
    return id;
}

// Descriptors arrive in one queue for all events, so objects whose events bring some are never
// forgotten: the event has to be read.
void wl_forget(u32 object) {
    if (object < c.object_count && c.kinds[object] != WL_DATA_SOURCE
        && c.kinds[object] != WL_KEYBOARD)
        c.kinds[object] = WL_NONE;
}

static void number_is_free(u32 id) {
    if (id >= c.object_count) return;
    c.kinds[id] = WL_NONE;
    c.unused = grown(c.unused, &c.unused_cap, c.unused_count + 1, sizeof *c.unused);
    c.unused[c.unused_count++] = id;
}

// ---- sending

static void hang_up(void) {
    c.dead = true;
}

static bool wait_for_socket(short events, int timeout_ms) {
    struct pollfd p = {.fd = c.fd, .events = events};
    int n;
    do
        n = poll(&p, 1, timeout_ms);
    while (n < 0 && errno == EINTR);
    return n > 0;
}

void wl_flush(void) {
    enum { PATIENCE_MS = 5000 };
    union {
        char bytes[CMSG_SPACE(sizeof c.out_fds)];
        struct cmsghdr align;
    } control = {{0}};
    for (size_t at = 0; at < c.out_len && !c.dead;) {
        struct msghdr m = {.msg_iov = &(struct iovec){c.out + at, c.out_len - at}, .msg_iovlen = 1};
        size_t fd_bytes = c.out_fd_count * sizeof(int);
        if (fd_bytes) {
            m.msg_control = control.bytes;
            m.msg_controllen = CMSG_SPACE(fd_bytes);
            struct cmsghdr *h = CMSG_FIRSTHDR(&m);
            *h = (struct cmsghdr){
                .cmsg_level = SOL_SOCKET, .cmsg_type = SCM_RIGHTS, .cmsg_len = CMSG_LEN(fd_bytes)};
            memcpy(CMSG_DATA(h), c.out_fds, fd_bytes);
        }
        ssize_t n = sendmsg(c.fd, &m, MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN && wait_for_socket(POLLOUT, PATIENCE_MS)) continue;
        if (n <= 0) {
            hang_up();
            break;
        }
        at += (size_t)n;
        for (; c.out_fd_count; c.out_fd_count--)
            close(c.out_fds[c.out_fd_count - 1]);
    }
    for (; c.out_fd_count; c.out_fd_count--)
        close(c.out_fds[c.out_fd_count - 1]);
    c.out_len = 0;
}

void wl_begin(u32 object, u32 request) {
    enum { LONGEST = 4096 }; // compositors refuse longer messages
    if (OUT_SIZE - c.out_len < LONGEST || c.out_fd_count == MAX_FDS) wl_flush();
    c.message = c.out_len;
    wl_put(object);
    wl_put(request);
}
void wl_put(u32 word) {
    memcpy(c.out + c.out_len, &word, 4);
    c.out_len += 4;
}
void wl_put_text(const char *s) {
    enum { MOST = 2000 };
    size_t len = strnlen(s, MOST);
    while (len == MOST && ((u8)s[len] & 0xC0) == 0x80)
        len--;                         // not in the middle of a character
    size_t padded = (len + 4) / 4 * 4; // at least one zero after it
    wl_put((u32)len + 1);
    memset(c.out + c.out_len, 0, padded);
    memcpy(c.out + c.out_len, s, len);
    c.out_len += padded;
}
void wl_put_fd(int fd) {
    int copy = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    if (copy >= 0)
        c.out_fds[c.out_fd_count++] = copy;
    else
        hang_up();
}
void wl_end(void) { // the size goes next to the request's code
    u32 code;
    memcpy(&code, c.out + c.message + 4, 4);
    code |= (u32)(c.out_len - c.message) << 16;
    memcpy(c.out + c.message + 4, &code, 4);
}
void wl_send_words(u32 object, u32 request, const u32 *words, size_t count) {
    wl_begin(object, request);
    for (size_t i = 0; i < count; i++)
        wl_put(words[i]);
    wl_end();
}

// ---- receiving

static void take_fds(struct msghdr *m) {
    for (struct cmsghdr *h = CMSG_FIRSTHDR(m); h; h = CMSG_NXTHDR(m, h)) {
        if (h->cmsg_level != SOL_SOCKET || h->cmsg_type != SCM_RIGHTS) continue;
        for (size_t i = 0; i < (h->cmsg_len - CMSG_LEN(0)) / sizeof(int); i++) {
            int fd;
            memcpy(&fd, CMSG_DATA(h) + i * sizeof(int), sizeof fd);
            if (c.in_fd_count < COUNT(c.in_fds))
                c.in_fds[c.in_fd_count++] = fd;
            else
                close(fd);
        }
    }
}

static bool receive(void) {
    if (c.in_start) memmove(c.in, c.in + c.in_start, c.in_end - c.in_start);
    c.in_end -= c.in_start;
    c.in_start = 0;
    union {
        char bytes[CMSG_SPACE(MAX_FDS * sizeof(int))];
        struct cmsghdr align;
    } control;
    struct msghdr m = {.msg_iov = &(struct iovec){c.in + c.in_end, IN_SIZE - c.in_end},
                       .msg_iovlen = 1,
                       .msg_control = control.bytes,
                       .msg_controllen = sizeof control.bytes};
    ssize_t n = recvmsg(c.fd, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) hang_up();
    if (n <= 0) return false;
    take_fds(&m);
    c.in_end += (size_t)n;
    return true;
}

static void protocol_event(WlEvent *e) { // from the display object itself
    enum { ERROR = 0, DELETE_ID = 1 };
    if (e->code == DELETE_ID) number_is_free(wl_u32(e));
    if (e->code != ERROR) return;
    u32 object = wl_u32(e), code = wl_u32(e);
    fprintf(stderr, "asusdisplay: the Wayland compositor reports error %u for object %u: %s\n",
            code, object, wl_text(e));
    hang_up();
}

bool wl_next(WlEvent *e) {
    while (!c.dead) {
        size_t have = c.in_end - c.in_start;
        u32 head[2] = {0};
        if (have >= sizeof head) memcpy(head, c.in + c.in_start, sizeof head);
        size_t size = head[1] >> 16;
        if (have >= sizeof head && (size < sizeof head || size % 4)) {
            hang_up();
            return false;
        }
        if (have < sizeof head || have < size) {
            if (!receive()) return false;
            continue;
        }
        const u8 *p = c.in + c.in_start;
        *e = (WlEvent){.object = head[0],
                       .code = head[1] & 0xFFFF,
                       .at = p + sizeof head,
                       .end = p + size,
                       .ok = true};
        bool made_by_it =
            head[0] >= SERVER_IDS; // the only such objects that we know of are clipboard offers
        e->kind = made_by_it                 ? WL_DATA_OFFER
                  : head[0] < c.object_count ? (WlKind)c.kinds[head[0]]
                                             : WL_NONE;
        c.in_start += size;
        if (e->kind == WL_DISPLAY)
            protocol_event(e);
        else if (e->kind != WL_NONE)
            return true;
    }
    return false;
}

bool wl_wait(int timeout_ms) {
    wl_flush();
    return !c.dead && wait_for_socket(POLLIN, timeout_ms);
}

static const u8 *take(WlEvent *e, size_t n) {
    if (!e->ok || (size_t)(e->end - e->at) < n) {
        e->ok = false;
        return NULL;
    }
    const u8 *p = e->at;
    e->at += n;
    return p;
}
u32 wl_u32(WlEvent *e) {
    u32 v = 0;
    const u8 *p = take(e, 4);
    if (p) memcpy(&v, p, 4);
    return v;
}
Bytes wl_array(WlEvent *e) {
    size_t len = wl_u32(e);
    const u8 *p = take(e, (len + 3) / 4 * 4);
    return p ? (Bytes){(u8 *)p, len} : (Bytes){0};
}
const char *wl_text(WlEvent *e) {
    Bytes b = wl_array(e);
    return b.len && !b.ptr[b.len - 1] ? (const char *)b.ptr : "";
}

int wl_take_fd(void) {
    if (!c.in_fd_count) return -1;
    int fd = c.in_fds[0];
    memmove(c.in_fds, c.in_fds + 1, --c.in_fd_count * sizeof(int));
    return fd;
}

// ---- connecting

static bool connect_to(const char *path) {
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    if (strlen(path) >= sizeof addr.sun_path) return false;
    copy_text(addr.sun_path, sizeof addr.sun_path, path);
    c.fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (c.fd >= 0 && connect(c.fd, (struct sockaddr *)&addr, sizeof addr) == 0) return true;
    if (c.fd >= 0) close(c.fd);
    c.fd = -1;
    return false;
}

bool wl_open(Err *err) {
    Arena a = {0};
    const char *name = env_get(&a, "WAYLAND_DISPLAY"), *folder = env_get(&a, "XDG_RUNTIME_DIR");
    const char *path = name && name[0] == '/' ? name
                       : name && folder       ? path_join(&a, folder, name)
                                              : NULL;
    bool ok = path && connect_to(path);
    if (!ok)
        fail(err, "Cannot connect to the Wayland compositor at %s", path ? path : "(no address)");
    arena_release(&a);
    if (!ok) return false;
    c.dead = false;
    c.object_count = 0;
    wl_new(WL_NONE);    // number 0 stands for no object
    wl_new(WL_DISPLAY); // and 1 for the connection
    return true;
}

void wl_close(void) {
    if (c.fd < 0) return;
    wl_flush();
    close(c.fd);
    for (; c.in_fd_count; c.in_fd_count--)
        close(c.in_fds[c.in_fd_count - 1]);
    free(c.kinds);
    free(c.unused);
    c.fd = -1;
    c.dead = true;
    c.kinds = NULL;
    c.unused = NULL;
    c.object_count = c.object_cap = c.unused_count = c.unused_cap = c.in_start = c.in_end =
        c.out_len = 0;
}
