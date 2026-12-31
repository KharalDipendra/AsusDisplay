// The X11 protocol: finding and opening the display, sending requests, telling replies, errors and events apart.
// Everything the server sends is checked for length before it is read.
#include "x11.h"
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <unistd.h>

enum { PACKET = 32, MAX_PACKET = 256 * 1024 * 1024 };

// ---------------------------------------------------------------- byte queues

static u8 *bytes_room(X11Bytes *b, size_t extra) {
    if (b->start == b->end) b->start = b->end = 0;
    if (b->cap - b->end >= extra) return b->ptr + b->end;
    size_t used = b->end - b->start;
    if (b->start) memmove(b->ptr, b->ptr + b->start, used);
    b->start = 0;
    b->end = used;
    if (b->cap - used < extra) {
        b->cap = MAX(b->cap * 2, used + extra);
        u8 *bigger = realloc(b->ptr, b->cap);
        if (!bigger) {
            fputs("asusdisplay: out of memory\n", stderr);
            abort();
        }
        b->ptr = bigger;
    }
    return b->ptr + b->end;
}
static void bytes_put(X11Bytes *b, const void *data, size_t len) {
    memcpy(bytes_room(b, len), data, len);
    b->end += len;
}
static void bytes_free(X11Bytes *b) {
    free(b->ptr);
    *b = (X11Bytes){0};
}

// ---------------------------------------------------------------- sending

static void hang_up(X11 *x) {
    x->dead = true;
    x->out_len = 0;
}

static void send_all(X11 *x, struct iovec *part, size_t parts) {
    union { char bytes[CMSG_SPACE(sizeof(int))]; struct cmsghdr align; } control = {0};
    struct msghdr m = {.msg_iov = part, .msg_iovlen = parts};
    if (x->out_fd >= 0) {
        m.msg_control = control.bytes;
        m.msg_controllen = sizeof control.bytes;
        struct cmsghdr *c = CMSG_FIRSTHDR(&m);
        *c = (struct cmsghdr){.cmsg_len = CMSG_LEN(sizeof(int)), .cmsg_level = SOL_SOCKET, .cmsg_type = SCM_RIGHTS};
        memcpy(CMSG_DATA(c), &x->out_fd, sizeof(int));
    }
    while (m.msg_iovlen && !x->dead) {
        ssize_t n = sendmsg(x->fd, &m, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return hang_up(x);
        m.msg_control = NULL;
        m.msg_controllen = 0;
        size_t done = (size_t)n;
        for (; m.msg_iovlen && done >= m.msg_iov->iov_len; m.msg_iov++, m.msg_iovlen--) done -= m.msg_iov->iov_len;
        if (m.msg_iovlen) {
            m.msg_iov->iov_base = (u8 *)m.msg_iov->iov_base + done;
            m.msg_iov->iov_len -= done;
        }
    }
    x->out_fd = -1;
}

void x11_flush(X11 *x) {
    if (!x->out_len || x->dead) return;
    struct iovec part = {x->out, x->out_len};
    send_all(x, &part, 1);
    x->out_len = 0;
}

u32 x11_send(X11 *x, u8 opcode, u8 detail, const u32 *words, size_t count, const void *data, size_t len) {
    static const u8 zeros[4];
    size_t pad = (4 - len % 4) % 4, total = 1 + count + (len + pad) / 4;
    u32 head[2] = {opcode | (u32)detail << 8 | (u32)total << 16};
    size_t head_len = 4;
    if (total > 0xFFFF) {                                         // the longer form that BIG-REQUESTS adds
        head[0] = opcode | (u32)detail << 8;
        head[1] = (u32)total + 1;
        head_len = 8;
    }
    x->sent++;
    if (x->dead) return x->sent;
    size_t small = head_len + count * 4;
    if (x->out_len + small + len + pad > sizeof x->out) x11_flush(x);
    if (x->out_len + small + len + pad <= sizeof x->out) {
        u8 *p = x->out + x->out_len;
        memcpy(p, head, head_len);
        if (count) memcpy(p + head_len, words, count * 4);
        if (len) memcpy(p + small, data, len);
        memcpy(p + small + len, zeros, pad);
        x->out_len += small + len + pad;
        return x->sent;
    }
    // Too big to copy: a picture or a long text goes out from where it is.
    struct iovec part[] = {{head, head_len}, {(void *)words, count * 4}, {(void *)data, len}, {(void *)zeros, pad}};
    send_all(x, part, COUNT(part));
    return x->sent;
}

void x11_send_fd(X11 *x, int fd) {
    x->out_fd = fd;
    x11_flush(x);
}

// ---------------------------------------------------------------- receiving

// Reads what has arrived. With `wait` it blocks until there is something.
static bool receive(X11 *x, size_t wanted, bool wait) {
    if (x->dead) return false;
    x11_flush(x);
    u8 *room = bytes_room(&x->in, MAX(wanted, (size_t)16 * 1024));
    for (;;) {
        ssize_t n = recv(x->fd, room, x->in.cap - x->in.end, MSG_DONTWAIT);
        if (n > 0) {
            x->in.end += (size_t)n;
            return true;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            hang_up(x);
            return false;
        }
        if (!wait) return false;
        poll(&(struct pollfd){.fd = x->fd, .events = POLLIN}, 1, -1);
    }
}

// Takes one whole packet out of the input, reading more if needed. NULL when nothing complete is there.
static const u8 *next_packet(X11 *x, size_t *len, bool wait) {
    for (size_t need = PACKET;;) {
        size_t have = x->in.end - x->in.start;
        const u8 *p = x->in.ptr + x->in.start;
        if (have >= PACKET) {
            int type = p[0] & 0x7F;
            if (type == X_REPLY || type == X_GENERIC_EVENT) need = PACKET + (size_t)get32(p + 4) * 4;
            if (need > MAX_PACKET) {
                hang_up(x);
                return NULL;
            }
        }
        if (have >= need) {
            x->in.start += need;
            *len = need;
            return p;
        }
        if (!receive(x, need - have, wait)) return NULL;
    }
}

// Notes which request the server had reached, and errors. Packets only carry the low 16 bits of the number.
static void take_note(X11 *x, const u8 *p) {
    if ((p[0] & 0x7F) == X_KEYMAP_NOTIFY) return;
    u32 seq = (x->sent & 0xFFFF0000u) | get16(p + 2);
    if ((i32)(seq - x->sent) > 0) seq -= 0x10000;
    x->seen = seq;
    if (p[0] == X_ERROR) {
        x->error_seq = seq;
        x->error_code = p[1];
    }
}
static bool is_done(const X11 *x, u32 request) { return (i32)(x->seen - request) >= 0; }

// Reads one packet and sorts it: events are held back for x11_next_event(). Returns replies.
static const u8 *read_and_sort(X11 *x, size_t *len, bool wait) {
    const u8 *p = next_packet(x, len, wait);
    if (!p) return NULL;
    take_note(x, p);
    if (p[0] > X_REPLY) bytes_put(&x->held, p, *len);
    return p;
}

const u8 *x11_reply(X11 *x, u32 request, size_t *len) {
    while (!x->dead) {
        size_t n;
        const u8 *p = read_and_sort(x, &n, true);
        if (!p) break;
        if (p[0] == X_REPLY && x->seen == request) {
            x->reply.start = x->reply.end = 0;
            bytes_put(&x->reply, p, n);
            if (len) *len = n;
            return x->reply.ptr;
        }
        if (is_done(x, request) && (p[0] == X_ERROR || x->seen != request)) break;
    }
    return NULL;
}

u32 x11_ping(X11 *x) { return x11_call(x, X_GET_INPUT_FOCUS, 0); }
void x11_wait_done(X11 *x, u32 request) {
    size_t len;
    while (!is_done(x, request) && read_and_sort(x, &len, true)) {}
}
bool x11_succeeded(X11 *x, u32 first) {
    x11_wait_done(x, x11_ping(x));
    return !x->dead && (i32)(x->error_seq - first) < 0;
}

const u8 *x11_next_event(X11 *x, size_t *len) {
    size_t n;
    while (x->held.start == x->held.end) if (!read_and_sort(x, &n, false)) return NULL;
    const u8 *p = x->held.ptr + x->held.start;
    n = PACKET + ((p[0] & 0x7F) == X_GENERIC_EVENT ? (size_t)get32(p + 4) * 4 : 0);
    x->event.start = x->event.end = 0;
    bytes_put(&x->event, p, n);                                   // a copy: handling it may hold back more events
    x->held.start += n;
    if (len) *len = n;
    return x->event.ptr;
}

// ---------------------------------------------------------------- small requests

u32 x11_new_id(X11 *x) { return x->id_base | (x->id_count++ & x->id_mask); }

bool x11_extension(X11 *x, const char *name, X11Extension *out) {
    size_t len = strlen(name);
    const u8 *r = x11_reply(x, x11_send(x, X_QUERY_EXTENSION, 0, X11_WORDS((u32)len), name, len), NULL);
    if (!r || !r[8]) return false;
    *out = (X11Extension){r[9], r[10], r[11]};
    return true;
}
u32 x11_atom(X11 *x, const char *name) {
    size_t len = strlen(name);
    const u8 *r = x11_reply(x, x11_send(x, X_INTERN_ATOM, 0, X11_WORDS((u32)len), name, len), NULL);
    return r ? get32(r + 8) : 0;
}
X11Property x11_get_property(X11 *x, u32 window, u32 property, bool remove) {
    size_t len;
    const u8 *r = x11_reply(x, x11_call(x, X_GET_PROPERTY, remove, window, property, 0, 0, MAX_PACKET / 8), &len);
    if (!r || !get32(r + 8)) return (X11Property){0};
    size_t bytes = (size_t)get32(r + 16) * (r[1] / 8);
    return (X11Property){r + PACKET, MIN(bytes, len - PACKET), get32(r + 8), r[1]};
}
void x11_set_property(X11 *x, u32 window, u32 property, u32 type, int format, const void *data, size_t count) {
    x11_send(x, X_CHANGE_PROPERTY, 0, X11_WORDS(window, property, type, (u32)format, (u32)count), data, count * (size_t)format / 8);
}
void x11_set_words(X11 *x, u32 window, u32 property, u32 type, const u32 *words, size_t count) {
    x11_set_property(x, window, property, type, 32, words, count);
}

// ---------------------------------------------------------------- opening

typedef struct { char host[256]; int display, screen; } DisplayName;

static bool parse_display(const char *text, DisplayName *out, Err *err) {
    const char *slash = strrchr(text, '/'), *name = slash ? slash + 1 : text, *colon = strrchr(name, ':');
    if (!colon || (size_t)(colon - name) >= sizeof out->host || sscanf(colon + 1, "%d.%d", &out->display, &out->screen) < 1 || out->display < 0)
        return fail(err, "Bad DISPLAY: %s", text);
    size_t len = (size_t)(colon - name);
    bool bracketed = len > 2 && name[0] == '[' && name[len - 1] == ']';  // [::1]:0
    memcpy(out->host, name + bracketed, len);
    out->host[len - (bracketed ? 2 : 0)] = 0;
    if (str_eq(out->host, "unix")) out->host[0] = 0;
    return true;
}

static int connect_local(int display) {
    // The abstract socket first: it is there even when /tmp is a private one.
    for (int abstract = 1; abstract >= 0; abstract--) {
        struct sockaddr_un addr = {.sun_family = AF_UNIX};
        int n = snprintf(addr.sun_path + abstract, sizeof addr.sun_path - (size_t)abstract, "/tmp/.X11-unix/X%d", display);
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return -1;
        socklen_t len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + (size_t)abstract + (size_t)n);
        if (connect(fd, (struct sockaddr *)&addr, len) == 0) return fd;
        close(fd);
    }
    return -1;
}
static int connect_tcp(const DisplayName *d) {
    char port[16];
    snprintf(port, sizeof port, "%d", 6000 + d->display);
    struct addrinfo *list, hints = {.ai_socktype = SOCK_STREAM};
    if (getaddrinfo(d->host, port, &hints, &list)) {
        errno = EHOSTUNREACH;                                             // it reports errors in its own numbers
        return -1;
    }
    int fd = -1;
    for (struct addrinfo *a = list; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (fd >= 0 && connect(fd, a->ai_addr, a->ai_addrlen)) {
            close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(list);
    return fd;
}

// One field of an Xauthority entry: a big-endian length, then that many bytes.
static bool auth_field(Bytes *file, Bytes *out) {
    if (file->len < 2) return false;
    size_t n = (size_t)file->ptr[0] << 8 | file->ptr[1];
    if (file->len - 2 < n) return false;
    *out = (Bytes){file->ptr + 2, n};
    file->ptr += 2 + n;
    file->len -= 2 + n;
    return true;
}
static bool bytes_are(Bytes b, const char *text) { return b.len == strlen(text) && memcmp(b.ptr, text, b.len) == 0; }

// Whether an entry is for the machine we are connected to. Local and loopback displays are filed under the host's name.
static bool auth_matches(int fd, int family, Bytes address) {
    enum { FAMILY_INTERNET = 0, FAMILY_INTERNET6 = 6, FAMILY_LOCAL = 256, FAMILY_WILD = 65535 };
    union { struct sockaddr any; struct sockaddr_in6 v6; struct sockaddr_in v4; struct sockaddr_un local; } peer = {0};
    socklen_t len = sizeof peer;
    getpeername(fd, &peer.any, &len);
    const u8 *ip = (const u8 *)&peer.v4.sin_addr;
    bool v4 = peer.any.sa_family == AF_INET, v6 = peer.any.sa_family == AF_INET6;
    bool loopback = (v4 && ip[0] == 127) || (v6 && IN6_IS_ADDR_LOOPBACK(&peer.v6.sin6_addr));
    char host[256] = "";
    gethostname(host, sizeof host - 1);
    if (family == FAMILY_WILD) return true;
    if (family == FAMILY_LOCAL) return ((!v4 && !v6) || loopback) && bytes_are(address, host);
    if (family == FAMILY_INTERNET) return v4 && address.len == 4 && memcmp(address.ptr, ip, 4) == 0;
    return family == FAMILY_INTERNET6 && v6 && address.len == 16 && memcmp(address.ptr, &peer.v6.sin6_addr, 16) == 0;
}

static const char COOKIE[] = "MIT-MAGIC-COOKIE-1";

static Bytes find_cookie(Arena *a, int fd, int display) {
    const char *home = env_get(a, "HOME"), *path = env_get(a, "XAUTHORITY");
    Bytes file, address, number, name, data;
    if (!path && home) path = path_join(a, home, ".Xauthority");
    if (!path || !read_bytes(a, path, &file, NULL)) return (Bytes){0};
    char wanted[16];
    snprintf(wanted, sizeof wanted, "%d", display);
    while (file.len >= 2) {
        int family = file.ptr[0] << 8 | file.ptr[1];
        file.ptr += 2;
        file.len -= 2;
        if (!auth_field(&file, &address) || !auth_field(&file, &number) || !auth_field(&file, &name) || !auth_field(&file, &data)) break;
        if ((number.len == 0 || bytes_are(number, wanted)) && bytes_are(name, COOKIE) && auth_matches(fd, family, address)) return data;
    }
    return (Bytes){0};
}

static void read_visuals(X11 *x, int depth, const u8 *visual, size_t count) {
    enum { VISUAL_SIZE = 24, TRUE_COLOR = 4 };
    for (; count; count--, visual += VISUAL_SIZE) {
        bool plain = visual[4] == TRUE_COLOR && get32(visual + 8) == 0xFF0000 && get32(visual + 12) == 0xFF00 && get32(visual + 16) == 0xFF;
        u32 id = get32(visual);
        if (!plain) continue;
        if (depth == 32 && !x->argb_visual) x->argb_visual = id;
        if (depth == 24 && (!x->rgb_visual || id == x->root_visual)) x->rgb_visual = id;
    }
}

// The server's greeting: identifier range, keycodes, then the screens with their depths and visuals.
static bool read_setup(X11 *x, const u8 *p, size_t len, Err *err) {
    if (len < 40) return fail(err, "The X server sent a short greeting");
    x->id_base = get32(p + 12);
    x->id_mask = get32(p + 16);
    x->max_request = (size_t)get16(p + 26) * 4;
    int screens = p[28], formats = p[29];
    x->min_keycode = p[34];
    x->max_keycode = p[35];
    size_t at = 40 + ((size_t)get16(p + 24) + 3) / 4 * 4 + (size_t)formats * 8;
    if (x->screen >= screens) x->screen = 0;
    for (int i = 0; i < screens; i++) {
        if (len < at + 40) return fail(err, "The X server sent a short greeting");
        const u8 *s = p + at;
        bool ours = i == x->screen;
        if (ours) {
            x->root = get32(s);
            x->root_colormap = get32(s + 4);
            x->root_width = get16(s + 20);
            x->root_height = get16(s + 22);
            x->root_visual = get32(s + 32);
            x->root_depth = s[38];
        }
        at += 40;
        for (int depths = s[39]; depths; depths--) {
            size_t count = len >= at + 8 ? get16(p + at + 2) : 0;
            if (len < at + 8 + count * 24) return fail(err, "The X server sent a short greeting");
            if (ours) read_visuals(x, p[at], p + at + 8, count);
            at += 8 + count * 24;
        }
    }
    return x->root ? true : fail(err, "The X server has no screen");
}

static bool read_exactly(X11 *x, size_t len) {
    while (x->in.end - x->in.start < len) if (!receive(x, len, true)) return false;
    return true;
}

static bool greet(X11 *x, Bytes cookie, Err *err) {
    size_t name_len = cookie.len ? sizeof COOKIE - 1 : 0;
    u8 hello[12 + 20 + 256] = {'l', 0, 11, 0, 0, 0, (u8)name_len, 0, (u8)cookie.len, 0};
    if (cookie.len > 255) return fail(err, "The Xauthority file is damaged");
    memcpy(hello + 12, COOKIE, name_len);
    if (cookie.len) memcpy(hello + 12 + (name_len + 3) / 4 * 4, cookie.ptr, cookie.len);
    size_t len = 12 + (name_len + 3) / 4 * 4 + (cookie.len + 3) / 4 * 4;
    memcpy(x->out, hello, len);
    x->out_len = len;
    if (!read_exactly(x, 8)) return fail(err, "The X server closed the connection");
    size_t total = 8 + (size_t)get16(x->in.ptr + 6) * 4;
    if (!read_exactly(x, total)) return fail(err, "The X server closed the connection");
    const u8 *p = x->in.ptr;
    if (p[0] != 1) return fail(err, "The X server refused the connection: %.*s", (int)MIN(total - 8, (size_t)p[1]), (const char *)p + 8);
    bool ok = read_setup(x, p, total, err);
    x->in.start += total;
    return ok;
}

static void enable_big_requests(X11 *x) {
    X11Extension big;
    if (!x11_extension(x, "BIG-REQUESTS", &big)) return;
    const u8 *r = x11_reply(x, x11_call(x, big.major, 0), NULL);
    if (r) x->max_request = (size_t)get32(r + 8) * 4;
}

bool x11_open(X11 *x, Err *err) {
    memset(x, 0, sizeof *x);
    x->fd = x->out_fd = -1;
    x->dead = true;
    DisplayName name = {0};
    const char *display = getenv("DISPLAY");
    if (str_empty(display)) return fail(err, "DISPLAY is not set");
    if (!parse_display(display, &name, err)) return false;
    x->screen = MAX(name.screen, 0);
    x->local = !name.host[0];
    x->fd = x->local ? connect_local(name.display) : connect_tcp(&name);
    if (x->fd < 0) return fail(err, "Cannot connect to the X server at %s: %s", display, strerror(errno));
    x->dead = false;
    Arena a = {0};
    bool ok = greet(x, find_cookie(&a, x->fd, name.display), err);
    arena_release(&a);
    if (ok) enable_big_requests(x);
    else x11_close(x);
    return ok;
}

void x11_close(X11 *x) {
    if (x->fd < 0) return;
    x11_flush(x);
    close(x->fd);
    x->fd = -1;
    x->dead = true;
    bytes_free(&x->in);
    bytes_free(&x->held);
    bytes_free(&x->reply);
    bytes_free(&x->event);
}
