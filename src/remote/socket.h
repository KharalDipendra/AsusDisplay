// What connection.c needs of the system's sockets, which differ in names and error codes.
#pragma once
#include "connection.h"
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#endif

// For TCP, and not handed on to programs that are started. `family` is AF_INET or AF_INET6.
Socket socket_open(int family);
// Has every call return at once instead of waiting.
bool socket_never_wait(Socket s);
// Waits until one of `events` (POLLIN, POLLOUT) happens: above 0 then, 0 when the time is over,
// below 0 on an error.
int socket_wait(Socket s, short events, int timeout_ms);
int socket_send(Socket s, const char *bytes, int len);

// About the call that has just failed: it only had to wait; or its socket is closed.
bool socket_was_busy(void);
bool socket_was_closed(void);
