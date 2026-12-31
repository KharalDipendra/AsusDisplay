// The socket to the X server: sending requests, and telling replies, errors and events apart.
// Everything that the server sends is checked for length before it is read.
#include "x11.h"
#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

// There is one display server, and everything that we know about it is in here.
X11 x11;

// ---- sending

static void hang_up(void) {
    x11.connection.state = X_HUNG_UP;
    x11.connection.out_len = 0;
}

// Drops the first `done` bytes of a message.
static void skip_sent(struct msghdr *m, size_t done) {
    while (m->msg_iovlen && done >= m->msg_iov->iov_len) {
        done -= m->msg_iov->iov_len;
        m->msg_iov++;
        m->msg_iovlen--;
    }
    if (!m->msg_iovlen) return;
    m->msg_iov->iov_base = (u8 *)m->msg_iov->iov_base + done;
    m->msg_iov->iov_len -= done;
}

static void send_all(struct iovec *part, size_t parts) {
    XConnection *c = &x11.connection;
    union {
        char bytes[CMSG_SPACE(sizeof(int))];
        struct cmsghdr align;
    } control = {0};
    struct msghdr m = {.msg_iov = part, .msg_iovlen = parts};
    if (c->fd_to_send >= 0) {
        m.msg_control = control.bytes;
        m.msg_controllen = sizeof control.bytes;
        struct cmsghdr *header = CMSG_FIRSTHDR(&m);
        *header = (struct cmsghdr){
            .cmsg_len = CMSG_LEN(sizeof(int)), .cmsg_level = SOL_SOCKET, .cmsg_type = SCM_RIGHTS};
        memcpy(CMSG_DATA(header), &c->fd_to_send, sizeof(int));
    }
    while (m.msg_iovlen && c->state == X_OPEN) {
        ssize_t n = sendmsg(c->fd, &m, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            hang_up();
            break;
        }
        m.msg_control = NULL;
        m.msg_controllen = 0;
        skip_sent(&m, (size_t)n);
    }
    c->fd_to_send = -1;
}

void x_flush(void) {
    XConnection *c = &x11.connection;
    if (!c->out_len || c->state != X_OPEN) return;
    struct iovec part = {c->out, c->out_len};
    send_all(&part, 1);
    c->out_len = 0;
}

// The opcode, the detail and the length in words. Returns how many bytes it takes: past 16 bits the
// length moves to a word of its own, as the BIG-REQUESTS extension has it.
static size_t request_header(u32 head[2], u8 opcode, u8 detail, size_t words) {
    head[0] = opcode | (u32)detail << 8;
    if (words <= UINT16_MAX) {
        head[0] |= (u32)words << 16;
        return 4;
    }
    head[1] = (u32)words + 1;
    return 8;
}

u32 x_send(u8 opcode, u8 detail, const u32 *words, size_t count, const void *data, size_t len) {
    static const u8 ZEROS[4];
    XConnection *c = &x11.connection;
    c->sent++;
    if (c->state != X_OPEN) return c->sent;

    size_t pad = padded(len) - len;
    u32 head[2];
    size_t head_len = request_header(head, opcode, detail, 1 + count + (len + pad) / 4);
    size_t fixed_len = head_len + count * 4, total = fixed_len + len + pad;
    if (c->out_len + total > sizeof c->out) x_flush();
    if (total <= sizeof c->out - c->out_len) {
        u8 *p = c->out + c->out_len;
        memcpy(p, head, head_len);
        if (count) memcpy(p + head_len, words, count * 4);
        if (len) memcpy(p + fixed_len, data, len);
        memcpy(p + fixed_len + len, ZEROS, pad);
        c->out_len += total;
        return c->sent;
    }
    // Too big to copy: a picture or a long text goes out from where it is.
    struct iovec part[] = {
        {head, head_len}, {(void *)words, count * 4}, {(void *)data, len}, {(void *)ZEROS, pad}};
    send_all(part, COUNT(part));
    return c->sent;
}

void x_send_fd(int fd) {
    x11.connection.fd_to_send = fd;
    x_flush();
}

u32 x_new_id(void) {
    XConnection *c = &x11.connection;
    return c->id_base | (c->id_count++ & c->id_mask);
}

// ---- receiving

bool x_receive(size_t wanted, bool wait) {
    enum { USUAL_READ = 16 * 1024 };
    XConnection *c = &x11.connection;
    if (c->state != X_OPEN) return false;
    x_flush();
    u8 *room = bytes_room(&c->in, MAX(wanted, (size_t)USUAL_READ));
    for (;;) {
        ssize_t n = recv(c->fd, room, c->in.room - c->in.end, MSG_DONTWAIT);
        if (n > 0) {
            c->in.end += (size_t)n;
            return true;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            hang_up();
            return false;
        }
        if (!wait) return false;
        // Where only the shortcuts need the server, the window must not freeze with it.
        enum { FOR_EVER = -1, PATIENCE_MS = 3000 };
        int limit = x11.purpose == X11_FOR_SHORTCUTS ? PATIENCE_MS : FOR_EVER;
        if (poll(&(struct pollfd){.fd = c->fd, .events = POLLIN}, 1, limit) == 0) {
            hang_up();
            return false;
        }
    }
}

// Replies and generic events say how many words follow the first 32 bytes.
static size_t packet_len(const u8 *p) {
    int type = p[0] & ~X_SENT_BY_CLIENT;
    if (type != X_REPLY && type != X_GENERIC_EVENT) return X_PACKET;
    return X_PACKET + (size_t)get32(p + 4) * 4;
}

// Takes one whole packet out of the input, reading more if needed. NULL when nothing complete is
// there.
static const u8 *next_packet(size_t *len, bool wait) {
    enum { LARGEST = 256 * 1024 * 1024 };
    XConnection *c = &x11.connection;
    for (;;) {
        size_t have = c->in.end - c->in.start, need = X_PACKET;
        const u8 *p = c->in.at + c->in.start;
        if (have >= X_PACKET) need = packet_len(p);
        if (need > LARGEST) {
            hang_up();
            return NULL;
        }
        if (have >= need) {
            c->in.start += need;
            *len = need;
            return p;
        }
        if (!x_receive(need - have, wait)) return NULL;
    }
}

// Notes which request the server had reached, and errors. Packets only carry the low 16 bits of the
// number.
static void take_note(const u8 *p) {
    XConnection *c = &x11.connection;
    if ((p[0] & ~X_SENT_BY_CLIENT) == X_KEYMAP_NOTIFY) return; // the one event without a number
    u32 request = (c->sent & 0xFFFF0000u) | get16(p + 2);
    if ((i32)(request - c->sent) > 0) request -= 0x10000;
    c->seen = request;
    if (p[0] == X_ERROR) c->failed = request;
}

static bool is_done(u32 request) {
    return (i32)(x11.connection.seen - request) >= 0;
}

// Reads one packet. Events are held back for x_next_event().
static const u8 *read_and_sort(size_t *len, bool wait) {
    const u8 *p = next_packet(len, wait);
    if (!p) return NULL;
    take_note(p);
    if (p[0] > X_REPLY) bytes_put(&x11.connection.held_events, p, *len);
    return p;
}

const void *x_reply(u32 request, size_t size, size_t *len) {
    XConnection *c = &x11.connection;
    while (c->state == X_OPEN) {
        size_t n;
        const u8 *p = read_and_sort(&n, true);
        if (!p) break;
        if (p[0] == X_REPLY && c->seen == request) {
            bytes_clear(&c->reply);
            bytes_put(&c->reply, p, n);
            if (len) *len = n;
            return n >= size ? c->reply.at : NULL;
        }
        if (is_done(request) && (p[0] == X_ERROR || c->seen != request)) break;
    }
    return NULL;
}

void x_wait_done(u32 request) {
    size_t len;
    while (!is_done(request) && read_and_sort(&len, true)) {
    }
}

bool x_succeeded(u32 first) {
    x_wait_done(x_ping());
    return x11.connection.state == X_OPEN && (i32)(x11.connection.failed - first) < 0;
}

const XEvent *x_next_event(size_t *len) {
    XConnection *c = &x11.connection;
    size_t n;
    while (c->held_events.start == c->held_events.end)
        if (!read_and_sort(&n, false)) return NULL;
    const u8 *p = c->held_events.at + c->held_events.start;
    *len = packet_len(p);
    // A copy, because handling it may hold back more events.
    bytes_clear(&c->event);
    bytes_put(&c->event, p, *len);
    c->held_events.start += *len;
    return (const XEvent *)c->event.at;
}

void x_close(void) {
    XConnection *c = &x11.connection;
    if (c->state == X_CLOSED) return;
    x_flush();
    close(c->fd);
    c->state = X_CLOSED;
    bytes_free(&c->in);
    bytes_free(&c->held_events);
    bytes_free(&c->reply);
    bytes_free(&c->event);
}
