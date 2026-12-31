// Messages: a header that says what a message is and where it goes, then its body.
#include "base/clock.h"
#include "base/error.h"
#include "base/text.h"
#include "../wire_linux.h"
#include "dbus.h"
#include <stdio.h>
#include <string.h>

// ---- the header

typedef struct {
    // 'l' for little-endian.
    u8 endian;
    u8 type, flags, version;
    u32 body_len, serial;
    // Of the list of fields that follows. The body starts at the next multiple of 8.
    u32 fields_len;
} Header;
_Static_assert(sizeof(Header) == 16, "as it is sent");

enum { NO_REPLY_EXPECTED = 1 };
enum {
    FIELD_PATH = 1,
    FIELD_INTERFACE = 2,
    FIELD_MEMBER = 3,
    FIELD_ERROR_NAME = 4,
    FIELD_REPLY_SERIAL = 5,
    FIELD_DESTINATION = 6,
    FIELD_SENDER = 7,
    FIELD_SIGNATURE = 8,
};

static size_t body_start(const Header *h) {
    return ((size_t)h->fields_len + sizeof *h + 7) & ~(size_t)7;
}

// ---- out

static void begin(DBus *b, BusMessageKind kind, u8 flags) {
    bytes_clear(&b->out);
    bytes_clear(&b->header);
    // dbus_send() fills in the rest.
    bytes_put(&b->header, &(Header){.endian = 'l', .type = (u8)kind, .flags = flags, .version = 1},
              sizeof(Header));
}

// Left out when the text is empty.
static void put_field(DBus *b, u8 code, const char *signature, const char *text) {
    BusWriter *w = &b->header;
    if (str_empty(text)) return;
    put_struct(w);
    put_byte(w, code);
    if (code == FIELD_SIGNATURE) {
        put_signature(w, signature);
        put_signature(w, text);
    } else {
        put_variant_text(w, signature, text);
    }
}

void dbus_begin_call(DBus *b, const char *destination, const char *path, const char *interface,
                     const char *member, const char *signature) {
    begin(b, BUS_CALL, 0);
    put_field(b, FIELD_PATH, "o", path);
    put_field(b, FIELD_INTERFACE, "s", interface);
    put_field(b, FIELD_MEMBER, "s", member);
    put_field(b, FIELD_DESTINATION, "s", destination);
    put_field(b, FIELD_SIGNATURE, "g", signature);
}

void dbus_begin_signal(DBus *b, const char *path, const char *interface, const char *member,
                       const char *signature) {
    begin(b, BUS_SIGNAL, NO_REPLY_EXPECTED);
    put_field(b, FIELD_PATH, "o", path);
    put_field(b, FIELD_INTERFACE, "s", interface);
    put_field(b, FIELD_MEMBER, "s", member);
    put_field(b, FIELD_SIGNATURE, "g", signature);
}

static void put_answer_fields(DBus *b, const DBusMessage *to, const char *signature) {
    put_struct(&b->header);
    put_byte(&b->header, FIELD_REPLY_SERIAL);
    put_variant_u32(&b->header, "u", to->serial);
    put_field(b, FIELD_DESTINATION, "s", to->sender);
    put_field(b, FIELD_SIGNATURE, "g", signature);
}

void dbus_begin_reply(DBus *b, const DBusMessage *to, const char *signature) {
    begin(b, BUS_RETURN, NO_REPLY_EXPECTED);
    put_answer_fields(b, to, signature);
}

void dbus_reply_error(DBus *b, const DBusMessage *to, const char *name, const char *text) {
    if (!to->wants_reply) return;
    begin(b, BUS_ERROR, NO_REPLY_EXPECTED);
    put_field(b, FIELD_ERROR_NAME, "s", name);
    put_answer_fields(b, to, "s");
    put_text(&b->out, text);
    dbus_send(b);
}

u32 dbus_send(DBus *b) {
    if (b->fd < 0 || b->failed) return 0;
    // 0 isn't allowed.
    if (!++b->serial) b->serial = 1;
    Header h;
    memcpy(&h, b->header.at, sizeof h);
    h.body_len = (u32)bytes_len(&b->out);
    h.serial = b->serial;
    h.fields_len = (u32)(bytes_len(&b->header) - sizeof h);
    memcpy(b->header.at, &h, sizeof h);
    put_struct(&b->header);
    // In one piece, so that the bus wakes up once.
    bytes_put(&b->header, b->out.at, bytes_len(&b->out));
    return dbus_send_bytes(b, b->header.at, bytes_len(&b->header)) ? b->serial : 0;
}

// ---- in

// The size of the message that a queue starts with, 0 when not even its header is there.
static size_t message_size(const ByteQueue *q) {
    Header h;
    if (bytes_len(q) < sizeof h) return 0;
    memcpy(&h, q->at + q->start, sizeof h);
    return body_start(&h) + h.body_len;
}

// Moves the first message of a queue to b->current, where the reader finds everything aligned.
static void take_message(DBus *b, ByteQueue *from, size_t size) {
    bytes_clear(&b->current);
    bytes_put(&b->current, from->at + from->start, size);
    from->start += size;
}

// Takes the next whole message out of the input, waiting that long for more of it at a time.
static bool receive_message(DBus *b, int timeout_ms) {
    enum { LARGEST = 64 << 20 };
    for (;;) {
        size_t have = bytes_len(&b->in), size = message_size(&b->in);
        if (size > LARGEST || (have && b->in.at[b->in.start] != 'l')) {
            b->failed = true;
            return false;
        }
        if (size && have >= size) {
            take_message(b, &b->in, size);
            return true;
        }
        if (!dbus_receive_bytes(b, size > have ? size - have : 1, timeout_ms)) return false;
    }
}

static bool read_field(BusReader *fields, DBusMessage *m) {
    read_struct(fields);
    u8 code = read_byte(fields);
    BusReader value = read_variant(fields);
    switch (code) {
    case FIELD_PATH: m->path = read_text_value(&value); break;
    case FIELD_INTERFACE: m->interface = read_text_value(&value); break;
    case FIELD_MEMBER: m->member = read_text_value(&value); break;
    case FIELD_ERROR_NAME: m->error = read_text_value(&value); break;
    case FIELD_REPLY_SERIAL: m->reply_to = read_u32(&value); break;
    case FIELD_SENDER: m->sender = read_text_value(&value); break;
    case FIELD_SIGNATURE: m->signature = read_text_value(&value); break;
    default: break;
    }
    return value.ok;
}

// Reads b->current. False when it makes no sense.
static bool parse_message(const DBus *b, DBusMessage *m) {
    const u8 *p = b->current.at;
    Header h;
    memcpy(&h, p, sizeof h);
    size_t body = body_start(&h);
    *m = (DBusMessage){.kind = (BusMessageKind)h.type,
                       .wants_reply = h.type == BUS_CALL && !(h.flags & NO_REPLY_EXPECTED),
                       .serial = h.serial,
                       .path = "",
                       .interface = "",
                       .member = "",
                       .error = "",
                       .sender = "",
                       .signature = "",
                       .body = p + body,
                       .body_len = h.body_len};
    // An array of fields starts with its length, which is the header's last member.
    BusReader header = {.start = p,
                        .at = p + offsetof(Header, fields_len),
                        .end = p + body,
                        .signature = "a(yv)",
                        .ok = true};
    BusReader fields = read_array(&header);
    while (read_item(&fields))
        if (!read_field(&fields, m)) return false;
    return fields.ok && signature_is_valid(m->signature);
}

bool dbus_next(DBus *b, DBusMessage *m) {
    for (;;) {
        size_t held = message_size(&b->held);
        if (held)
            take_message(b, &b->held, held);
        else if (b->fd < 0 || !receive_message(b, 0))
            return false;
        if (parse_message(b, m)) return true;
    }
}

BusReader dbus_body(const DBusMessage *m) {
    return (BusReader){.start = m->body,
                       .at = m->body,
                       .end = m->body + m->body_len,
                       .signature = m->signature,
                       .ok = true};
}

static bool fail_with_answer(const DBusMessage *answer, Err *err) {
    BusReader r = dbus_body(answer);
    const char *text = read_text_value(&r);
    return fail(err, "%s", *text ? text : answer->error);
}

bool dbus_call(DBus *b, int timeout_ms, DBusMessage *answer, Err *err) {
    u32 serial = dbus_send(b);
    u64 deadline = now_ms() + (u64)timeout_ms;
    while (serial && !b->failed) {
        u64 now = now_ms();
        if (!receive_message(b, now < deadline ? (int)(deadline - now) : 0)) {
            if (now >= deadline) return fail(err, "No answer over D-Bus");
            continue;
        }
        DBusMessage m;
        if (!parse_message(b, &m)) continue;
        bool is_answer = m.kind == BUS_RETURN || m.kind == BUS_ERROR;
        if (!is_answer || m.reply_to != serial) {
            bytes_put(&b->held, b->current.at, bytes_len(&b->current));
            continue;
        }
        if (answer) *answer = m;
        return m.kind == BUS_RETURN || fail_with_answer(&m, err);
    }
    return fail(err, "The D-Bus connection is closed");
}

// ---- calls to the bus itself

void dbus_add_match(DBus *b, const char *rule) {
    dbus_begin_call(b, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "AddMatch", "s");
    put_text(&b->out, rule);
    dbus_send(b);
}

void dbus_watch_owner(DBus *b, const char *name) {
    char rule[256];
    snprintf(rule, sizeof rule,
             "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
             "member='NameOwnerChanged',arg0='%s'",
             name);
    dbus_add_match(b, rule);
}

const char *dbus_new_owner(const DBusMessage *m, const char *name) {
    bool is_news = m->kind == BUS_SIGNAL && str_eq(m->member, "NameOwnerChanged")
                   && str_eq(m->sender, "org.freedesktop.DBus");
    if (!is_news) return NULL;
    BusReader r = dbus_body(m);
    const char *changed = read_text_value(&r);
    // The old owner.
    read_text_value(&r);
    const char *owner = read_text_value(&r);
    return r.ok && str_eq(changed, name) ? owner : NULL;
}
