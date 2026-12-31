// A small D-Bus client: calls, signals and answers over the bus's Unix socket.
//
//   dbus_begin_call(bus, ...);  put_text(&bus->out, "x");  ...  dbus_send(bus);
//
//   DBusMessage m;
//   while (dbus_next(bus, &m)) {
//       BusReader r = dbus_body(&m);
//       const char *name = read_text_value(&r);  ...  if (r.ok) use it
//   }
//
// The names of programs, objects, interfaces and members are those of the D-Bus specification: a
// message goes to a program by its bus name, there to an object by its path, and calls a member of
// one of the object's interfaces.
#pragma once
#include "dbus_values.h"
#include "base/arena.h"
#include "base/error.h"

typedef struct {
    // -1 when closed.
    int fd;
    // The bus hung up.
    bool failed;
    // The unique name that the bus gave us.
    char name[64];
    // The number of the last message sent.
    u32 serial;
    // The message that is being written: its body, and what comes before it.
    BusWriter out, header;
    // What has arrived, messages that came while a call was waiting, and the message handed out
    // last.
    ByteQueue in, held, current;
} DBus;

// ---- dbus_connection_linux.c

bool dbus_open_session(DBus *b, Err *err);
bool dbus_open_system(DBus *b, Err *err);
void dbus_close(DBus *b);
// For dbus_message_linux.c: all of it, and as much as has arrived within that time.
bool dbus_send_bytes(DBus *b, const void *data, size_t len);
bool dbus_receive_bytes(DBus *b, size_t wanted, int timeout_ms);
// %41 becomes A: addresses and file links are written like that.
char *percent_decode(Arena *a, const char *s);

// ---- dbus_message_linux.c

typedef enum { BUS_CALL = 1, BUS_RETURN = 2, BUS_ERROR = 3, BUS_SIGNAL = 4 } BusMessageKind;
typedef struct {
    BusMessageKind kind;
    bool wants_reply;
    // Its own number, and that of the call that it answers.
    u32 serial, reply_to;
    // Never NULL, empty when missing.
    const char *path, *interface, *member, *error, *sender, *signature;
    const u8 *body;
    size_t body_len;
} DBusMessage;

// `signature` says what the body will hold.
void dbus_begin_call(DBus *b, const char *destination, const char *path, const char *interface,
                     const char *member, const char *signature);
void dbus_begin_signal(DBus *b, const char *path, const char *interface, const char *member,
                       const char *signature);
void dbus_begin_reply(DBus *b, const DBusMessage *to, const char *signature);
// Sends what was begun and returns its number, 0 when it failed.
u32 dbus_send(DBus *b);
void dbus_reply_error(DBus *b, const DBusMessage *to, const char *name, const char *text);

// The next message that has arrived. Valid until the next call.
bool dbus_next(DBus *b, DBusMessage *m);
BusReader dbus_body(const DBusMessage *m);
// Sends what was begun and waits for the answer. False on an error answer or a time-out. Other
// messages are kept for dbus_next().
bool dbus_call(DBus *b, int timeout_ms, DBusMessage *answer, Err *err);

// ---- dbus_message_linux.c: calls to the bus itself

// Asks for the signals that match the rule.
void dbus_add_match(DBus *b, const char *rule);
// Asks to be told when a program takes or gives up `name`.
void dbus_watch_owner(DBus *b, const char *name);
// That news: who has the name, "" for nobody. NULL for any other message.
const char *dbus_new_owner(const DBusMessage *m, const char *name);
