#include "socket.h"
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

Socket socket_open(int family) {
    return socket(family, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
}
void socket_close(Socket s) {
    close(s);
}

bool socket_never_wait(Socket s) {
    return fcntl(s, F_SETFL, O_NONBLOCK) == 0 && fcntl(s, F_SETFD, FD_CLOEXEC) == 0;
}
int socket_wait(Socket s, short events, int timeout_ms) {
    struct pollfd p = {.fd = s, .events = events};
    return poll(&p, 1, timeout_ms);
}
int socket_send(Socket s, const char *bytes, int len) {
    // Without the flag the program would be killed when the other side has hung up.
    return (int)send(s, bytes, (size_t)len, MSG_NOSIGNAL);
}

bool socket_was_busy(void) {
    return errno == EAGAIN || errno == EINPROGRESS || errno == EINTR;
}
bool socket_was_closed(void) {
    return errno == EBADF || errno == EINVAL || errno == ENOTSOCK;
}
