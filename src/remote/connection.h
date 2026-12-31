// The connection between the command-line tool and a running app. The tool asks the app to do its
// work, so the two never talk to a monitor at the same time. One line of text goes each way over
// loopback TCP. The port and a random token are in the file daemon.addr, which only the user can
// read.
#pragma once
#include "base/json.h"

// ---- where the app listens (endpoint.c)

typedef struct {
    u16 port;
    bool is_v6;
    // 127.x.x.x
    u32 ipv4;
    // Empty when there is none.
    char token[80];
} Endpoint;

// Takes loopback addresses only.
bool endpoint_parse(const char *text, Endpoint *out);
bool endpoint_read(Endpoint *out);
bool endpoint_write(u16 port, const char *token, Err *err);
void endpoint_remove(void);

enum { TOKEN_TEXT = 33 };
// False without a random generator. Then the app must not listen.
bool token_make(char out[TOKEN_TEXT]);
// The command after "AUTH token ", or NULL when the token is wrong.
const char *auth_strip(const char *line, const char *token);

// ---- sockets

#ifdef _WIN32
typedef u64 Socket;
#else
typedef int Socket;
#endif
#define NO_SOCKET ((Socket) - 1)
enum {
    IPC_MAX_QUESTION = 64 * 1024,
    // The whole status of many monitors.
    IPC_MAX_ANSWER = 1024 * 1024,
};

Socket ipc_connect(const Endpoint *e, u32 timeout_ms);
// On 127.0.0.1, at any free port.
Socket ipc_listen(u16 *port);
// Waits for a caller. NO_SOCKET once the listener is closed.
Socket ipc_accept(Socket listener);
void socket_close(Socket s);
// Whether the other side has closed the connection, so that nobody waits for an answer.
bool socket_was_left(Socket s);

// Without the white space at its end. The end of the stream ends the line too. NULL when it is
// empty, longer than `most`, not UTF-8, or not complete within the timeout, however slowly
// the other side sends.
char *socket_read_line(Arena *a, Socket s, size_t most, u32 timeout_ms);
// Gives up after two seconds.
bool socket_write(Socket s, const void *data, size_t len);

// ---- asking the running app

// Sends one line, such as "SHOW", and returns the answer. NULL when no app is running or it does
// not answer in time.
char *ipc_send_line(Arena *a, const char *line, u32 timeout_ms);

// How much longer than the app may take the asking side waits. The app then always gets to say what
// went wrong.
enum { IPC_MARGIN_MS = 1000 };

typedef enum {
    IPC_ANSWERED,
    // Nothing listens, so nobody else uses the monitors.
    IPC_NOT_RUNNING,
    // An app is there, and may be at work on the monitors.
    IPC_NO_ANSWER,
} IpcResult;
// The same for a query of the command-line tool (query.h).
IpcResult ipc_request(Arena *a, const Json *request, u32 timeout_ms, Json **reply);
