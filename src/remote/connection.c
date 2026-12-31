#include "connection.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/config.h"
#include "base/file.h"
#include "base/random.h"
#include "base/text.h"
#include "base/thread.h"
#include "base/utf8.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

enum { CONNECT_LIMIT_MS = 150, WRITE_LIMIT_MS = 2000, ACCEPT_QUEUE = 128 };

// ---- daemon.addr

static bool parse_port(const char *text, u16 *out) {
    u32 port = 0;
    const char *c = text;
    for (; is_digit((u8)*c); c++) {
        port = port * 10 + (u32)(*c - '0');
        if (port > UINT16_MAX) return false;
    }
    *out = (u16)port;
    return c > text && !*c;
}

// "127.0.0.1:43210" or "[::1]:43210".
static bool parse_address(const char *text, size_t len, Endpoint *out) {
    char host[64];
    if (len >= sizeof host) return false;
    memcpy(host, text, len);
    host[len] = 0;
    char *colon = strrchr(host, ':');
    if (!colon || !parse_port(colon + 1, &out->port)) return false;
    *colon = 0;

    struct in6_addr v6;
    struct in_addr v4;
    if (host[0] == '[') {
        if (colon[-1] != ']') return false;
        colon[-1] = 0;
        out->v6 = true;
        return inet_pton(AF_INET6, host + 1, &v6) == 1 && IN6_IS_ADDR_LOOPBACK(&v6);
    }
    if (inet_pton(AF_INET, host, &v4) != 1) return false;
    out->ipv4 = ntohl(v4.s_addr);
    return out->ipv4 >> 24 == 127;
}

static size_t word_length(const char *s) {
    size_t n = 0;
    while (s[n] && !is_space((u8)s[n]))
        n++;
    return n;
}
static const char *skip_spaces(const char *s) {
    while (is_space((u8)*s))
        s++;
    return s;
}

bool endpoint_parse(const char *text, Endpoint *out) {
    *out = (Endpoint){0};
    const char *address = skip_spaces(text);
    size_t address_len = word_length(address);
    const char *token = skip_spaces(address + address_len);
    size_t token_len = word_length(token);
    if (!address_len || token_len >= sizeof out->token || !parse_address(address, address_len, out))
        return false;
    memcpy(out->token, token, token_len);
    return true;
}
bool endpoint_read(Endpoint *out) {
    Arena t = {0};
    char *text = read_text(&t, config_path(&t, "daemon.addr"));
    bool ok = text && endpoint_parse(text, out);
    arena_release(&t);
    return ok;
}
bool endpoint_write(u16 port, const char *token, Err *err) {
    if (str_empty(token)) return fail(err, "no token to protect the local connection");
    Arena t = {0};
    char *path = config_path(&t, "daemon.addr"),
         *text = str_fmt(&t, "127.0.0.1:%u %s\n", port, token);
    bool ok = write_atomic(path, text, strlen(text), true, err) || fail_context(err, "%s", path);
    arena_release(&t);
    return ok;
}
void endpoint_remove(void) {
    Arena t = {0};
    remove_file(config_path(&t, "daemon.addr"));
    arena_release(&t);
}

// ---- token

bool token_make(char out[33]) {
    u8 random[16];
    out[0] = 0;
    if (!random_bytes(random, sizeof random)) return false;
    for (size_t i = 0; i < sizeof random; i++)
        snprintf(out + 2 * i, 3, "%02x", random[i]);
    return true;
}

// Takes the same time wherever the first wrong character is, so the token cannot be guessed piece
// by piece.
static bool same_token(const char *given, size_t given_len, const char *expected) {
    if (given_len != strlen(expected)) return false;
    u8 difference = 0;
    for (size_t i = 0; i < given_len; i++)
        difference |= (u8)(given[i] ^ expected[i]);
    return difference == 0;
}
const char *auth_strip(const char *line, const char *token) {
    line = skip_spaces(line);
    if (!token) return line;
    if (!str_starts(line, "AUTH ")) return NULL;
    const char *given = line + 5, *space = strchr(given, ' ');
    if (!space || is_blank(space) || !same_token(given, (size_t)(space - given), token))
        return NULL;
    return skip_spaces(space);
}

// ---- sockets

#ifdef _WIN32
bool net_start(void) {
    static Mutex lock = MUTEX_INIT;
    static bool started;
    mutex_lock(&lock);
    WSADATA info;
    if (!started) started = WSAStartup(MAKEWORD(2, 2), &info) == 0;
    bool ok = started;
    mutex_unlock(&lock);
    return ok;
}
void socket_close(Socket s) {
    closesocket(s);
}
static Socket new_socket(int family) {
    return WSASocketW(family, SOCK_STREAM, IPPROTO_TCP, NULL, 0,
                      WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
}
static bool set_nonblocking(Socket s) {
    return ioctlsocket(s, (long)FIONBIO, &(u_long){1}) == 0;
}
static bool must_wait(void) {
    return WSAGetLastError() == WSAEWOULDBLOCK;
}
static bool listener_closed(void) {
    int code = WSAGetLastError();
    return code == WSAENOTSOCK || code == WSAEINVAL || code == WSAEINTR
           || code == WSANOTINITIALISED;
}
#define poll WSAPoll
enum { SEND_FLAGS = 0 };
#else
bool net_start(void) {
    return true;
}
void socket_close(Socket s) {
    close(s);
}
static Socket new_socket(int family) {
    return socket(family, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
}
static bool set_nonblocking(Socket s) {
    return fcntl(s, F_SETFL, O_NONBLOCK) == 0 && fcntl(s, F_SETFD, FD_CLOEXEC) == 0;
}
static bool must_wait(void) {
    return errno == EAGAIN || errno == EINPROGRESS || errno == EINTR;
}
static bool listener_closed(void) {
    return errno == EBADF || errno == EINVAL || errno == ENOTSOCK;
}
enum { SEND_FLAGS = MSG_NOSIGNAL };
#endif

// Every wait counts towards one deadline, so a peer that sends a byte now and then cannot hold us
// longer.
static bool wait_ready(Socket s, short events, u64 deadline) {
    for (;;) {
        u64 now = now_ms();
        if (now >= deadline) return false;
        struct pollfd p = {.fd = s, .events = events};
        int ready = poll(&p, 1, (int)(deadline - now));
        if (ready > 0) return true;
        if (ready < 0 && !must_wait()) return false;
    }
}

char *socket_read_line(Arena *a, Socket s, u32 timeout_ms) {
    u64 deadline = now_ms() + timeout_ms;
    Buf line = {.arena = a};
    char chunk[4096];
    for (bool complete = false; !complete;) {
        int n = (int)recv(s, chunk, sizeof chunk, 0);
        if (n < 0 && must_wait() && wait_ready(s, POLLIN, deadline)) continue;
        if (n < 0) return NULL;
        const char *end = memchr(chunk, '\n', (size_t)n);
        complete = end || n == 0;
        buf_putn(&line, chunk, end ? (size_t)(end + 1 - chunk) : (size_t)n);
        if (line.len > IPC_MAX_LINE || (!complete && now_ms() >= deadline)) return NULL;
    }
    if (!line.len || !utf8_valid(&(Bytes){(u8 *)buf_str(&line), line.len})) return NULL;
    while (line.len && is_space((u8)line.ptr[line.len - 1]))
        line.len--;
    return buf_str(&line);
}

bool socket_write(Socket s, const void *data, size_t len) {
    u64 deadline = now_ms() + WRITE_LIMIT_MS;
    for (const char *p = data; len;) {
        int n = (int)send(s, p, (int)MIN(len, (size_t)1 << 20), SEND_FLAGS);
        if (n < 0 && must_wait() && wait_ready(s, POLLOUT, deadline)) continue;
        if (n <= 0) return false;
        p += n;
        len -= (size_t)n;
    }
    return true;
}

Socket ipc_connect(const Endpoint *e, u32 timeout_ms) {
    struct sockaddr_in v4 = {
        .sin_family = AF_INET, .sin_port = htons(e->port), .sin_addr.s_addr = htonl(e->ipv4)};
    struct sockaddr_in6 v6 = {
        .sin6_family = AF_INET6, .sin6_port = htons(e->port), .sin6_addr = IN6ADDR_LOOPBACK_INIT};
    const struct sockaddr *address = e->v6 ? (const struct sockaddr *)&v6
                                           : (const struct sockaddr *)&v4;
    Socket s = net_start() ? new_socket(address->sa_family) : NO_SOCKET;
    if (s == NO_SOCKET) return NO_SOCKET;
    bool connected = set_nonblocking(s) && connect(s, address, e->v6 ? sizeof v6 : sizeof v4) == 0;
    if (!connected && must_wait() && wait_ready(s, POLLOUT, now_ms() + timeout_ms)) {
        int problem = 0;
        socklen_t size = sizeof problem;
        connected = getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&problem, &size) == 0
                    && problem == 0;
    }
    if (connected) return s;
    socket_close(s);
    return NO_SOCKET;
}

Socket ipc_listen(u16 *port) {
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    socklen_t size = sizeof address;
    Socket s = net_start() ? new_socket(AF_INET) : NO_SOCKET;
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
    for (;;) {
        Socket s = accept(listener, NULL, NULL);
        if (s != NO_SOCKET) {
            if (set_nonblocking(s)) return s;
            socket_close(s);
        } else if (listener_closed())
            return NO_SOCKET;
        else if (!must_wait())
            sleep_ms(50); // out of file handles, or the caller hung up already: try again
    }
}

// ---- talking to the running app

char *ipc_send_line(Arena *a, const char *line, u32 timeout_ms) {
    Endpoint e;
    if (!endpoint_read(&e)) return NULL;
    Socket s = ipc_connect(&e, CONNECT_LIMIT_MS);
    if (s == NO_SOCKET) return NULL;
    char *message = *e.token ? str_fmt(a, "AUTH %s %s\n", e.token, line) : str_fmt(a, "%s\n", line);
    char *reply = socket_write(s, message, strlen(message)) ? socket_read_line(a, s, timeout_ms)
                                                            : NULL;
    socket_close(s);
    return reply;
}

Json *ipc_request(Arena *a, const Json *request, u32 timeout_ms) {
    char *text = ipc_send_line(a, str_fmt(a, "CLI %s", json_text(a, request, false)), timeout_ms);
    Json *reply = text ? json_parse(a, text, NULL) : NULL;
    return json_is(json_get(reply, "ok"), JSON_BOOL) ? reply : NULL;
}
