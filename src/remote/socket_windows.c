#include "socket.h"

Socket socket_open(int family) {
    // The library counts how often it was started, so once more for every socket does no harm.
    WSADATA info;
    if (WSAStartup(MAKEWORD(2, 2), &info) != 0) return NO_SOCKET;
    return WSASocketW(family, SOCK_STREAM, IPPROTO_TCP, NULL, 0,
                      WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
}
void socket_close(Socket s) {
    closesocket(s);
}

bool socket_never_wait(Socket s) {
    return ioctlsocket(s, (long)FIONBIO, &(u_long){1}) == 0;
}
int socket_wait(Socket s, short events, int timeout_ms) {
    WSAPOLLFD p = {.fd = s, .events = events};
    return WSAPoll(&p, 1, timeout_ms);
}
int socket_send(Socket s, const char *bytes, int len) {
    return send(s, bytes, len, 0);
}

bool socket_was_busy(void) {
    return WSAGetLastError() == WSAEWOULDBLOCK;
}
bool socket_was_closed(void) {
    int code = WSAGetLastError();
    return code == WSAENOTSOCK || code == WSAEINVAL || code == WSAEINTR
           || code == WSANOTINITIALISED;
}
