// A small D-Bus client: calls, signals and serving methods over the bus's Unix socket.
//
// Writing a message:   dbus_begin(...); put_text(&bus->out, "x"); ...; dbus_send(bus);
// Reading a message:   BusReader r = dbus_body(m); const char *name = read_text_value(&r); ...; if (!r.ok) ignore it;
// Messages come from other programs, so a reader checks every length and simply stops being ok when something is off.
#pragma once
#include "../base/base.h"

typedef struct { u8 *ptr; size_t len, cap; } BusWriter;

typedef struct {
    int fd;                                                           // -1 when closed
    bool failed;                                                      // the bus hung up
    char name[64];                                                    // our unique name
    u32 serial;
    BusWriter out;                                                    // the body of the message being written
    BusWriter header;
    u8 *in;
    size_t in_start, in_end, in_cap;
    u8 *held;                                                         // messages that came while a call was waiting
    size_t held_start, held_end, held_cap;
    u8 *current;                                                      // the message handed out last
    size_t current_cap;
} DBus;

typedef enum { BUS_CALL = 1, BUS_RETURN, BUS_ERROR, BUS_SIGNAL } BusMessageKind;
typedef struct {
    BusMessageKind kind;
    bool wants_reply;
    u32 serial, reply_to;
    const char *path, *interface, *member, *error, *sender, *signature;  // never NULL, empty when missing
    const u8 *body;
    size_t body_len;
} DBusMessage;

bool dbus_open_session(DBus *b, Err *err);
bool dbus_open_system(DBus *b, Err *err);
void dbus_close(DBus *b);

void dbus_begin_call(DBus *b, const char *to, const char *path, const char *interface, const char *member, const char *signature);
void dbus_begin_signal(DBus *b, const char *path, const char *interface, const char *member, const char *signature);
void dbus_begin_reply(DBus *b, const DBusMessage *to, const char *signature);
u32 dbus_send(DBus *b);                                               // sends what was begun and returns its number, 0 when it failed
void dbus_reply_error(DBus *b, const DBusMessage *to, const char *name, const char *text);
// Sends what was begun and waits for the answer. False on an error answer or a time-out; other messages are kept for dbus_next().
bool dbus_call(DBus *b, int timeout_ms, DBusMessage *answer, Err *err);
bool dbus_next(DBus *b, DBusMessage *m);                              // the next message that has arrived; valid until the next call
void dbus_watch(DBus *b, const char *rule);                           // asks for the signals that match
void dbus_watch_owner(DBus *b, const char *name);                     // asks to be told when a program takes or gives up `name`
const char *dbus_new_owner(const DBusMessage *m, const char *name);   // that news: who has it now, "" for nobody. NULL for any other message
char *percent_decode(Arena *a, const char *s);                        // %41 becomes A; bus addresses and file links are written like that

// ---------------------------------------------------------------- values going out

void put_u32(BusWriter *w, u32 v);
static inline void put_i32(BusWriter *w, i32 v) { put_u32(w, (u32)v); }
static inline void put_bool(BusWriter *w, bool v) { put_u32(w, v); }
void put_byte(BusWriter *w, u8 v);
void put_text(BusWriter *w, const char *s);                           // also object paths
void put_signature(BusWriter *w, const char *s);
void put_struct(BusWriter *w);                                        // the start of a struct or dictionary entry: only alignment
typedef struct { size_t length_at, first; } BusArray;
BusArray put_array(BusWriter *w, int element_align);
void put_array_end(BusWriter *w, BusArray a);
void put_variant_text(BusWriter *w, const char *signature, const char *s);  // signature "s" or "o"
void put_variant_u32(BusWriter *w, const char *signature, u32 v);     // "u", "i" or "b"
void put_entry_text(BusWriter *w, const char *key, const char *value);  // one a{sv} entry
void put_entry_u32(BusWriter *w, const char *key, const char *signature, u32 v);

// ---------------------------------------------------------------- values coming in

typedef struct {
    const u8 *start, *at, *end;
    const char *signature, *element, *element_end;                    // what is still to come; the element type inside an array
    bool ok;
} BusReader;
BusReader dbus_body(const DBusMessage *m);
// Each fails, and returns 0 or "", unless the next value has that type.
u32 read_u32(BusReader *r);                                           // u, i or b
u64 read_u64(BusReader *r);                                           // t
const char *read_text_value(BusReader *r);                            // s, o or g
BusReader read_array(BusReader *r);                                   // steps over the array; read it through the result
bool read_item(BusReader *items);                                     // steps to the next element; false after the last. Skips what was left unread
bool read_struct(BusReader *r);                                       // steps into a struct or dictionary entry
BusReader read_variant(BusReader *r);                                 // steps over it; the result reads the value inside
bool reader_is(const BusReader *r, const char *signature);            // whether that is exactly what is still to come
