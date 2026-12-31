// The command-line tool asks a running app to do its work, so the two never talk to a monitor at the same time.
// One line of JSON over loopback TCP. The port and a random token are in daemon.addr, readable only by the user.
#pragma once
#include "../base/json.h"

enum { IPC_MAX_LINE = 64 * 1024 };
#ifdef _WIN32
typedef u64 Socket;
#else
typedef int Socket;
#endif
#define NO_SOCKET ((Socket)-1)

typedef struct { u16 port; bool v6; u32 ipv4; char token[80]; } Endpoint;  // ipv4 is 127.x.x.x; empty token = none
bool endpoint_parse(const char *text, Endpoint *out);         // loopback addresses only
bool endpoint_read(Endpoint *out);
bool endpoint_write(u16 port, const char *token, Err *err);
void endpoint_remove(void);
bool token_make(char out[33]);                                // false without a random generator: do not listen then
const char *auth_strip(const char *line, const char *token);  // the command after "AUTH token ", or NULL
bool net_start(void);                                         // WSAStartup; does nothing on Linux
// Without trailing white space. The end of the stream ends the line too. NULL when it is empty, longer than IPC_MAX_LINE,
// not UTF-8, or not complete within the timeout, however slowly the other side sends.
char *socket_read_line(Arena *a, Socket s, u32 timeout_ms);
bool socket_write(Socket s, const void *data, size_t len);   // gives up after two seconds
void socket_close(Socket s);
Socket ipc_connect(const Endpoint *e, u32 timeout_ms);
Socket ipc_listen(u16 *port);                                 // 127.0.0.1, any free port
Socket ipc_accept(Socket listener);                           // waits; NO_SOCKET once the listener is closed
// Sends {"cmd": ...} and returns the reply, or NULL when no app is running or it does not answer in time.
Json *ipc_request(Arena *a, const Json *request, u32 timeout_ms);
char *ipc_send_line(Arena *a, const char *line, u32 timeout_ms);  // one raw line ("SHOW") and its answer
