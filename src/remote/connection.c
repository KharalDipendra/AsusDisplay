#include "connection.h"
#include "socket.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/text.h"
#include "base/utf8.h"
#include <string.h>

enum { CONNECT_LIMIT_MS = 150, WRITE_LIMIT_MS = 2000, ACCEPT_QUEUE = 128 };

// ---- opening

// Every wait counts towards one deadline, so a peer that sends a byte now and then cannot hold us
// longer.
static bool wait_until(Socket s, short events, u64 deadline) {
    for (;;) {
        u64 now = now_ms();
        if (now >= deadline) return false;
        int ready = socket_wait(s, events, (int)(deadline - now));
        if (ready > 0) return true;
        if (ready < 0 && !socket_was_busy()) return false;
    }
}

static bool connect_within(Socket s, const struct sockaddr *address, socklen_t size,
                           u32 timeout_ms) {
    if (!socket_never_wait(s)) return false;
    if (connect(s, address, size) == 0) return true;
    if (!socket_was_busy() || !wait_until(s, POLLOUT, now_ms() + timeout_ms)) return false;
    int problem = 0;
    socklen_t problem_size = sizeof problem;
    return getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&problem, &problem_size) == 0
           && problem == 0;
}

Socket ipc_connect(const Endpoint *e, u32 timeout_ms) {
    struct sockaddr_in v4 = {.sin_family = AF_INET, .sin_port = htons(e->port)};
    struct sockaddr_in6 v6 = {.sin6_family = AF_INET6, .sin6_port = htons(e->port)};
    v4.sin_addr.s_addr = htonl(e->ipv4);
    v6.sin6_addr = in6addr_loopback;
    Socket s = socket_open(e->is_v6 ? AF_INET6 : AF_INET);
    if (s == NO_SOCKET) return NO_SOCKET;
    bool ok = e->is_v6 ? connect_within(s, (struct sockaddr *)&v6, sizeof v6, timeout_ms)
                       : connect_within(s, (struct sockaddr *)&v4, sizeof v4, timeout_ms);
    if (ok) return s;
    socket_close(s);
    return NO_SOCKET;
}

Socket ipc_listen(u16 *port) {
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t size = sizeof address;
    Socket s = socket_open(AF_INET);
    if (s == NO_SOCKET) return NO_SOCKET;
    if (bind(s, (struct sockaddr *)&address, sizeof address) == 0 && listen(s, ACCEPT_QUEUE) == 0
        && getsockname(s, (struct sockaddr *)&address, &size) == 0) {
        *port = ntohs(address.sin_port);
        return s;
    }
    socket_close(s);
    return NO_SOCKET;
}

Socket ipc_accept(Socket listener) {
    // Out of file handles, or the caller hung up already. It gets better by itself.
    enum { PAUSE_AFTER_ERROR_MS = 50 };
    for (;;) {
        Socket s = accept(listener, NULL, NULL);
        if (s != NO_SOCKET) {
            if (socket_never_wait(s)) return s;
            socket_close(s);
        } else if (socket_was_closed()) {
            return NO_SOCKET;
        } else if (!socket_was_busy()) {
            sleep_ms(PAUSE_AFTER_ERROR_MS);
        }
    }
}

bool socket_was_left(Socket s) {
    char next;
    int n = (int)recv(s, &next, 1, MSG_PEEK);
    return n == 0 || (n < 0 && !socket_was_busy());
}

// ---- lines

static char *finish_line(Buf *line) {
    if (!line->len || !utf8_valid(&(Bytes){(u8 *)buf_str(line), line->len})) return NULL;
    while (line->len && is_space((u8)line->ptr[line->len - 1]))
        line->len--;
    return buf_str(line);
}

char *socket_read_line(Arena *a, Socket s, size_t most, u32 timeout_ms) {
    u64 deadline = now_ms() + timeout_ms;
    Buf line = {.arena = a};
    for (;;) {
        char chunk[4096];
        int n = (int)recv(s, chunk, sizeof chunk, 0);
        if (n < 0) {
            if (socket_was_busy() && wait_until(s, POLLIN, deadline)) continue;
            return NULL;
        }
        const char *end = memchr(chunk, '\n', (size_t)n);
        buf_putn(&line, chunk, end ? (size_t)(end + 1 - chunk) : (size_t)n);
        if (line.len > most) return NULL;
        if (end || n == 0) return finish_line(&line);
        if (now_ms() >= deadline) return NULL;
    }
}

bool socket_write(Socket s, const void *data, size_t len) {
    enum { MOST_AT_ONCE = 1 << 20 };
    u64 deadline = now_ms() + WRITE_LIMIT_MS;
    const char *rest = data;
    while (len) {
        int n = socket_send(s, rest, (int)MIN(len, (size_t)MOST_AT_ONCE));
        if (n < 0 && socket_was_busy() && wait_until(s, POLLOUT, deadline)) continue;
        if (n <= 0) return false;
        rest += n;
        len -= (size_t)n;
    }
    return true;
}

// ---- asking the running app

static IpcResult talk(Arena *a, const char *line, u32 timeout_ms, char **reply) {
    Endpoint e;
    *reply = NULL;
    if (!endpoint_read(&e)) return IPC_NOT_RUNNING;
    Socket s = ipc_connect(&e, CONNECT_LIMIT_MS);
    if (s == NO_SOCKET) return IPC_NOT_RUNNING;
    const char *message = *e.token ? str_fmt(a, "AUTH %s %s\n", e.token, line)
                                   : str_fmt(a, "%s\n", line);
    if (socket_write(s, message, strlen(message)))
        *reply = socket_read_line(a, s, IPC_MAX_ANSWER, timeout_ms);
    socket_close(s);
    return *reply ? IPC_ANSWERED : IPC_NO_ANSWER;
}

char *ipc_send_line(Arena *a, const char *line, u32 timeout_ms) {
    char *reply;
    talk(a, line, timeout_ms, &reply);
    return reply;
}

IpcResult ipc_request(Arena *a, const Json *request, u32 timeout_ms, Json **reply) {
    char *text;
    const char *line = str_fmt(a, "CLI %s", json_text(a, request, false));
    IpcResult result = talk(a, line, timeout_ms, &text);
    *reply = text ? json_parse(a, text, NULL) : NULL;
    return result == IPC_ANSWERED && !*reply ? IPC_NO_ANSWER : result;
}
