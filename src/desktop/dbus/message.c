// The D-Bus wire protocol: signing in, framing messages, and reading and writing values.
#include "dbus.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

enum { MAX_MESSAGE = 64 * 1024 * 1024, SIGN_IN_TIMEOUT_MS = 2000 };

static u8 *grow(u8 *ptr, size_t *cap, size_t needed) {
    if (needed <= *cap) return ptr;
    *cap = MAX(needed, *cap * 2);
    ptr = realloc(ptr, *cap);
    if (!ptr) {
        fputs("asusdisplay: out of memory\n", stderr);
        abort();
    }
    return ptr;
}
static u32 load32(const u8 *p) {
    u32 v;
    memcpy(&v, p, 4);
    return v;
}
static size_t align_up(size_t n, size_t to) {
    return (n + to - 1) / to * to;
}

// ---- writing values

static u8 *extend(BusWriter *w, size_t align, size_t size) {
    size_t at = align_up(w->len, align);
    w->ptr = grow(w->ptr, &w->cap, at + size + 256);
    memset(w->ptr + w->len, 0, at - w->len);
    w->len = at + size;
    return w->ptr + at;
}
void put_u32(BusWriter *w, u32 v) {
    memcpy(extend(w, 4, 4), &v, 4);
}
void put_byte(BusWriter *w, u8 v) {
    *extend(w, 1, 1) = v;
}
void put_text(BusWriter *w, const char *s) {
    size_t n = strlen(s);
    put_u32(w, (u32)n);
    memcpy(extend(w, 1, n + 1), s, n + 1);
}
void put_signature(BusWriter *w, const char *s) {
    size_t n = strlen(s);
    put_byte(w, (u8)n);
    memcpy(extend(w, 1, n + 1), s, n + 1);
}
void put_struct(BusWriter *w) {
    extend(w, 8, 0);
}

// An array starts with its length in bytes, which does not count the padding before the first
// element.
BusArray put_array(BusWriter *w, int element_align) {
    put_u32(w, 0);
    size_t length_at = w->len - 4;
    extend(w, (size_t)element_align, 0);
    return (BusArray){length_at, w->len};
}
void put_array_end(BusWriter *w, BusArray a) {
    u32 length = (u32)(w->len - a.first);
    memcpy(w->ptr + a.length_at, &length, 4);
}
void put_variant_text(BusWriter *w, const char *signature, const char *s) {
    put_signature(w, signature);
    put_text(w, s);
}
void put_variant_u32(BusWriter *w, const char *signature, u32 v) {
    put_signature(w, signature);
    put_u32(w, v);
}
void put_entry_text(BusWriter *w, const char *key, const char *value) {
    put_struct(w);
    put_text(w, key);
    put_variant_text(w, "s", value);
}
void put_entry_u32(BusWriter *w, const char *key, const char *signature, u32 v) {
    put_struct(w);
    put_text(w, key);
    put_variant_u32(w, signature, v);
}

// ---- reading values

static size_t fixed_size(char type) {
    switch (type) {
    case 'y': return 1;
    case 'n':
    case 'q': return 2;
    case 'b':
    case 'i':
    case 'u':
    case 'h': return 4;
    case 'x':
    case 't':
    case 'd': return 8;
    default: return 0;
    }
}
static size_t alignment(char type) {
    if (fixed_size(type)) return fixed_size(type);
    if (type == '(' || type == '{') return 8;
    return type == 'g' || type == 'v' ? 1 : 4;
}

// Length of the one complete type at the start of a signature, 0 when it is not valid.
static size_t type_length(const char *s, int depth) {
    if (depth > 32 || !*s) return 0;
    if (fixed_size(*s) || *s == 's' || *s == 'o' || *s == 'g' || *s == 'v') return 1;
    if (*s == 'a') {
        size_t n = type_length(s + 1, depth + 1);
        return n ? n + 1 : 0;
    }
    if (*s != '(' && *s != '{') return 0;
    char close = *s == '(' ? ')' : '}';
    size_t at = 1;
    while (s[at] != close) {
        size_t n = type_length(s + at, depth + 1);
        if (!n) return 0;
        at += n;
    }
    return at > 1 ? at + 1 : 0;
}

static char next_type(BusReader *r) {
    while (*r->signature == ')' || *r->signature == '}')
        r->signature++;
    if (r->element && r->signature >= r->element_end) return 0;
    return *r->signature;
}

static const u8 *take(BusReader *r, size_t align, size_t size) {
    size_t at = align_up((size_t)(r->at - r->start), align), total = (size_t)(r->end - r->start);
    if (!r->ok || at > total || size > total - at) {
        r->ok = false;
        return NULL;
    }
    r->at = r->start + at + size;
    return r->start + at;
}

static bool expect(BusReader *r, const char *types) {
    char type = next_type(r);
    if (!r->ok || !type || !strchr(types, type)) return r->ok = false;
    r->signature++;
    return true;
}

u32 read_u32(BusReader *r) {
    const u8 *p = expect(r, "uib") ? take(r, 4, 4) : NULL;
    return p ? load32(p) : 0;
}
u64 read_u64(BusReader *r) {
    const u8 *p = expect(r, "t") ? take(r, 8, 8) : NULL;
    u64 v = 0;
    if (p) memcpy(&v, p, 8);
    return v;
}
static u8 read_byte(BusReader *r) {
    const u8 *p = expect(r, "y") ? take(r, 1, 1) : NULL;
    return p ? *p : 0;
}

static const char *take_text(BusReader *r, size_t n) {
    const u8 *text = take(r, 1, n + 1);
    if (!text || text[n] || memchr(text, 0, n)) {
        r->ok = false;
        return "";
    }
    return (const char *)text;
}
const char *read_text_value(BusReader *r) {
    bool short_length = next_type(r) == 'g';
    if (!expect(r, "sog")) return "";
    const u8 *n = take(r, short_length ? 1 : 4, short_length ? 1 : 4);
    return n ? take_text(r, short_length ? *n : load32(n)) : "";
}

BusReader read_array(BusReader *r) {
    BusReader items = {.ok = false, .signature = "", .element = ""};
    size_t element = next_type(r) == 'a' ? type_length(r->signature + 1, 0) : 0;
    if (!element || !expect(r, "a")) {
        r->ok = false;
        return items;
    }
    const u8 *n = take(r, 4, 4);
    size_t size = n ? load32(n) : 0;
    const u8 *first = n ? take(r, alignment(*r->signature), 0) : NULL;
    if (!first || !take(r, 1, size)) return items;
    items = (BusReader){
        r->start, first, first + size, r->signature + element, r->signature, r->signature + element,
        true};
    r->signature += element;
    return items;
}

bool read_struct(BusReader *r) {
    return expect(r, "({") && take(r, 8, 0);
}

BusReader read_variant(BusReader *r);

static void skip_value(BusReader *r) {
    char type = next_type(r);
    if (fixed_size(type)) {
        r->signature++;
        take(r, fixed_size(type), fixed_size(type));
    } else if (type == 'a') {
        read_array(r);
    } else if (type == 'v') {
        read_variant(r);
    } else if (type == '(' || type == '{') {
        read_struct(r); // its members come up next
    } else {
        read_text_value(r);
    }
}

bool read_item(BusReader *items) {
    while (items->ok && next_type(items))
        skip_value(items);
    if (!items->ok || items->at >= items->end) return false;
    items->signature = items->element;
    return true;
}

BusReader read_variant(BusReader *r) {
    BusReader value = {.ok = false, .signature = ""};
    const u8 *n = expect(r, "v") ? take(r, 1, 1) : NULL;
    const char *signature = n ? take_text(r, *n) : "";
    if (!n || !*signature || type_length(signature, 0) != *n) {
        r->ok = false;
        return value;
    }
    value = (BusReader){r->start, r->at, r->end, signature, NULL, NULL, r->ok};
    BusReader after = value;
    static _Thread_local int depth; // variants inside variants inside variants...
    if (++depth > 32) after.ok = false;
    while (after.ok && next_type(&after))
        skip_value(&after);
    depth--;
    r->at = after.at;
    r->ok = value.ok = after.ok;
    return value;
}

BusReader dbus_body(const DBusMessage *m) {
    return (BusReader){m->body, m->body, m->body + m->body_len, m->signature, NULL, NULL, true};
}
bool reader_is(const BusReader *r, const char *signature) {
    return r->ok && str_eq(r->signature, signature);
}

// ---- messages out

enum {
    FIELD_PATH = 1,
    FIELD_INTERFACE,
    FIELD_MEMBER,
    FIELD_ERROR,
    FIELD_REPLY_TO,
    FIELD_DESTINATION,
    FIELD_SENDER,
    FIELD_SIGNATURE
};
enum { FLAG_NO_REPLY = 1, HEADER_FIXED = 12 };

static void put_field(BusWriter *w, u8 code, const char *signature, const char *text) {
    if (str_empty(text)) return;
    put_struct(w);
    put_byte(w, code);
    put_signature(w, signature);
    if (*signature == 'g')
        put_signature(w, text);
    else
        put_text(w, text);
}

static void begin(DBus *b, BusMessageKind kind, u8 flags) {
    const u8 fixed[HEADER_FIXED + 4] = {'l', (u8)kind, flags,
                                        1}; // lengths and serial are filled in by dbus_send
    b->out.len = b->header.len = 0;
    memcpy(extend(&b->header, 1, sizeof fixed), fixed, sizeof fixed);
}
void dbus_begin_call(DBus *b, const char *to, const char *path, const char *interface,
                     const char *member, const char *signature) {
    begin(b, BUS_CALL, 0);
    put_field(&b->header, FIELD_PATH, "o", path);
    put_field(&b->header, FIELD_INTERFACE, "s", interface);
    put_field(&b->header, FIELD_MEMBER, "s", member);
    put_field(&b->header, FIELD_DESTINATION, "s", to);
    put_field(&b->header, FIELD_SIGNATURE, "g", signature);
}
void dbus_begin_signal(DBus *b, const char *path, const char *interface, const char *member,
                       const char *signature) {
    begin(b, BUS_SIGNAL, FLAG_NO_REPLY);
    put_field(&b->header, FIELD_PATH, "o", path);
    put_field(&b->header, FIELD_INTERFACE, "s", interface);
    put_field(&b->header, FIELD_MEMBER, "s", member);
    put_field(&b->header, FIELD_SIGNATURE, "g", signature);
}
static void begin_answer(DBus *b, BusMessageKind kind, const DBusMessage *to, const char *error,
                         const char *signature) {
    begin(b, kind, FLAG_NO_REPLY);
    put_struct(&b->header);
    put_byte(&b->header, FIELD_REPLY_TO);
    put_variant_u32(&b->header, "u", to->serial);
    put_field(&b->header, FIELD_ERROR, "s", error);
    put_field(&b->header, FIELD_DESTINATION, "s", to->sender);
    put_field(&b->header, FIELD_SIGNATURE, "g", signature);
}
void dbus_begin_reply(DBus *b, const DBusMessage *to, const char *signature) {
    begin_answer(b, BUS_RETURN, to, NULL, signature);
}

static bool send_bytes(DBus *b, const u8 *p, size_t len) {
    while (len && !b->failed) {
        ssize_t n = send(b->fd, p, len, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            b->failed = true;
            break;
        }
        p += n;
        len -= (size_t)n;
    }
    return !b->failed;
}
u32 dbus_send(DBus *b) {
    if (b->fd < 0 || b->failed) return 0;
    if (!++b->serial) b->serial = 1;
    u32 body = (u32)b->out.len, fields = (u32)(b->header.len - HEADER_FIXED - 4);
    memcpy(b->header.ptr + 4, &body, 4);
    memcpy(b->header.ptr + 8, &b->serial, 4);
    memcpy(b->header.ptr + HEADER_FIXED, &fields, 4);
    extend(&b->header, 8, 0);
    if (body)
        memcpy(extend(&b->header, 1, body), b->out.ptr,
               body); // one write, so the bus wakes up once
    return send_bytes(b, b->header.ptr, b->header.len) ? b->serial : 0;
}
void dbus_reply_error(DBus *b, const DBusMessage *to, const char *name, const char *text) {
    if (!to->wants_reply) return;
    begin_answer(b, BUS_ERROR, to, name, "s");
    put_text(&b->out, text);
    dbus_send(b);
}

// ---- messages in

static bool receive(DBus *b, size_t wanted, int timeout_ms) {
    if (b->failed) return false;
    if (b->in_start) {
        memmove(b->in, b->in + b->in_start, b->in_end - b->in_start);
        b->in_end -= b->in_start;
        b->in_start = 0;
    }
    b->in = grow(b->in, &b->in_cap, b->in_end + MAX(wanted, (size_t)4096));
    if (timeout_ms && poll(&(struct pollfd){.fd = b->fd, .events = POLLIN}, 1, timeout_ms) <= 0)
        return false;
    ssize_t n = recv(b->fd, b->in + b->in_end, b->in_cap - b->in_end, MSG_DONTWAIT);
    if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR)) b->failed = true;
    if (n <= 0) return false;
    b->in_end += (size_t)n;
    return true;
}

// The size of the message that starts at `p`, 0 when its header is not all there or makes no sense.
static size_t message_size(const u8 *p, size_t have) {
    if (have < HEADER_FIXED + 4) return 0;
    u64 fields = load32(p + HEADER_FIXED), body = load32(p + 4);
    return (size_t)(align_up(HEADER_FIXED + 4 + fields, 8) + body);
}

// Moves the next whole message from the input to b->current. Waits up to `timeout_ms` for more
// bytes.
static size_t read_raw(DBus *b, int timeout_ms) {
    for (size_t wanted = 0;;) {
        size_t have = b->in_end - b->in_start, size = message_size(b->in + b->in_start, have);
        if (size > MAX_MESSAGE || (have && b->in[b->in_start] != 'l')) {
            b->failed = true;
            return 0;
        }
        if (size && have >= size) {
            b->current = grow(b->current, &b->current_cap, size);
            memcpy(b->current, b->in + b->in_start, size);
            b->in_start += size;
            return size;
        }
        wanted = size > have ? size - have : 1;
        if (!receive(b, wanted, timeout_ms)) return 0;
    }
}

static bool parse(const u8 *p, size_t size, DBusMessage *m) {
    size_t fields = load32(p + HEADER_FIXED), body = align_up(HEADER_FIXED + 4 + fields, 8);
    *m = (DBusMessage){.kind = (BusMessageKind)p[1],
                       .wants_reply = p[1] == BUS_CALL && !(p[2] & FLAG_NO_REPLY),
                       .serial = load32(p + 8),
                       .path = "",
                       .interface = "",
                       .member = "",
                       .error = "",
                       .sender = "",
                       .signature = "",
                       .body = p + body,
                       .body_len = size - body};
    BusReader r = {p, p + HEADER_FIXED, p + body, "a(yv)", NULL, NULL, true};
    BusReader list = read_array(&r);
    while (read_item(&list)) {
        read_struct(&list);
        u8 code = read_byte(&list);
        BusReader value = read_variant(&list);
        switch (code) {
        case FIELD_PATH: m->path = read_text_value(&value); break;
        case FIELD_INTERFACE: m->interface = read_text_value(&value); break;
        case FIELD_MEMBER: m->member = read_text_value(&value); break;
        case FIELD_ERROR: m->error = read_text_value(&value); break;
        case FIELD_REPLY_TO: m->reply_to = read_u32(&value); break;
        case FIELD_SENDER: m->sender = read_text_value(&value); break;
        case FIELD_SIGNATURE: m->signature = read_text_value(&value); break;
        default: break;
        }
        if (!value.ok) return false;
    }
    if (!list.ok) return false;
    for (const char *s = m->signature; *s;) { // so that readers may trust it
        size_t n = type_length(s, 0);
        if (!n) return false;
        s += n;
    }
    return true;
}

bool dbus_next(DBus *b, DBusMessage *m) {
    for (;;) {
        size_t size = message_size(b->held + b->held_start, b->held_end - b->held_start);
        if (size) {
            b->current = grow(b->current, &b->current_cap, size);
            memcpy(b->current, b->held + b->held_start, size);
            b->held_start += size;
        } else {
            b->held_start = b->held_end = 0;
            size = b->fd >= 0 ? read_raw(b, 0) : 0;
        }
        if (!size) return false;
        if (parse(b->current, size, m)) return true; // a message that makes no sense is dropped
    }
}

static void hold(DBus *b, size_t size) {
    b->held = grow(b->held, &b->held_cap, b->held_end + size);
    memcpy(b->held + b->held_end, b->current, size);
    b->held_end += size;
}

bool dbus_call(DBus *b, int timeout_ms, DBusMessage *answer, Err *err) {
    DBusMessage m;
    u32 serial = dbus_send(b);
    u64 deadline = now_ms() + (u64)timeout_ms;
    while (serial && !b->failed) {
        u64 now = now_ms();
        size_t size = read_raw(b, now < deadline ? (int)(deadline - now) : 0);
        if (!size && now >= deadline) return fail(err, "No answer over D-Bus");
        if (!size || !parse(b->current, size, &m)) continue;
        if (m.reply_to != serial || (m.kind != BUS_RETURN && m.kind != BUS_ERROR)) {
            hold(b, size);
            continue;
        }
        if (answer) *answer = m;
        if (m.kind == BUS_RETURN) return true;
        BusReader r = dbus_body(&m);
        const char *text = read_text_value(&r);
        return fail(err, "%s", *text ? text : m.error);
    }
    return fail(err, "The D-Bus connection is closed");
}

// ---- connecting

static bool connect_to(DBus *b, const char *name, bool abstract) {
    struct sockaddr_un addr = {.sun_family = AF_UNIX};
    size_t n = strlen(name);
    if (!n || n + 1 >= sizeof addr.sun_path) return false;
    memcpy(addr.sun_path + abstract, name, n);
    b->fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (b->fd < 0) return false;
    socklen_t len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + abstract + n);
    if (connect(b->fd, (struct sockaddr *)&addr, len) == 0) return true;
    close(b->fd);
    b->fd = -1;
    return false;
}

static int hex_value(int c) {
    return is_digit(c)                                ? c - '0'
           : to_lower(c) >= 'a' && to_lower(c) <= 'f' ? to_lower(c) - 'a' + 10
                                                      : -1;
}
char *percent_decode(Arena *a, const char *s) {
    Buf out = {.arena = a};
    for (; *s; s++) {
        int high = *s == '%' ? hex_value(s[1]) : -1, low = high >= 0 ? hex_value(s[2]) : -1;
        if (low < 0) {
            buf_putc(&out, *s);
            continue;
        }
        buf_putc(&out, (char)(high << 4 | low));
        s += 2;
    }
    return buf_str(&out);
}

// Addresses read "unix:path=/run/user/1000/bus,guid=..." with odd characters as %xx, and several
// are parted by semicolons.
static bool connect_address(DBus *b, const char *address) {
    Arena a = {0};
    StrList list = str_split(&a, address, ';');
    bool ok = false;
    for (size_t i = 0; i < list.len && !ok; i++) {
        if (!str_starts(list.at[i], "unix:")) continue;
        StrList options = str_split(&a, list.at[i] + 5, ',');
        for (size_t k = 0; k < options.len && !ok; k++) {
            bool abstract = str_starts(options.at[k], "abstract=");
            if (!abstract && !str_starts(options.at[k], "path=")) continue;
            ok = connect_to(b, percent_decode(&a, strchr(options.at[k], '=') + 1), abstract);
        }
    }
    arena_release(&a);
    return ok;
}

// The bus knows who we are from the socket itself; we only have to name our user id, in hex of its
// decimal digits.
static bool sign_in(DBus *b, Err *err) {
    char uid[16], hello[64] = "";
    snprintf(uid, sizeof uid, "%u", (unsigned)getuid());
    int len = 1 + snprintf(hello + 1, sizeof hello - 1, "AUTH EXTERNAL ");
    for (const char *d = uid; *d; d++)
        len += snprintf(hello + len, sizeof hello - (size_t)len, "%02x", *d);
    len += snprintf(hello + len, sizeof hello - (size_t)len, "\r\n");
    if (!send_bytes(b, (const u8 *)hello, (size_t)len))
        return fail(err, "The D-Bus connection is closed");
    while (!b->in_end || !memchr(b->in, '\n', b->in_end)) {
        if (!receive(b, 1, SIGN_IN_TIMEOUT_MS)) return fail(err, "The D-Bus daemon did not answer");
    }
    if (b->in_end < 2 || memcmp(b->in, "OK", 2)) return fail(err, "The D-Bus daemon refused us");
    b->in_end = 0;
    if (!send_bytes(b, (const u8 *)"BEGIN\r\n", 7))
        return fail(err, "The D-Bus connection is closed");
    DBusMessage answer;
    dbus_begin_call(b, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "Hello", "");
    if (!dbus_call(b, SIGN_IN_TIMEOUT_MS, &answer, err)) return false;
    BusReader r = dbus_body(&answer);
    copy_text(b->name, sizeof b->name, read_text_value(&r));
    return true;
}

static bool open_bus(DBus *b, const char *address, const char *fallback, Err *err) {
    *b = (DBus){.fd = -1};
    if (!(address && connect_address(b, address)) && !(fallback && connect_to(b, fallback, false)))
        return fail(err, "No D-Bus daemon");
    struct timeval limit = {.tv_sec = 2}; // a stuck bus must not freeze the window for ever
    setsockopt(b->fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    if (sign_in(b, err)) return true;
    dbus_close(b);
    return false;
}
bool dbus_open_session(DBus *b, Err *err) {
    Arena a = {0};
    const char *runtime = env_get(&a, "XDG_RUNTIME_DIR");
    bool ok = open_bus(b, env_get(&a, "DBUS_SESSION_BUS_ADDRESS"),
                       runtime ? path_join(&a, runtime, "bus") : NULL, err);
    arena_release(&a);
    return ok;
}
bool dbus_open_system(DBus *b, Err *err) {
    Arena a = {0};
    bool ok = open_bus(b, env_get(&a, "DBUS_SYSTEM_BUS_ADDRESS"), "/run/dbus/system_bus_socket",
                       err);
    arena_release(&a);
    return ok;
}

void dbus_close(DBus *b) {
    if (b->fd >= 0) close(b->fd);
    free(b->out.ptr);
    free(b->header.ptr);
    free(b->in);
    free(b->held);
    free(b->current);
    *b = (DBus){.fd = -1};
}

void dbus_watch(DBus *b, const char *rule) {
    dbus_begin_call(b, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "AddMatch", "s");
    put_text(&b->out, rule);
    dbus_send(b);
}

void dbus_watch_owner(DBus *b, const char *name) {
    char rule[256];
    snprintf(
        rule, sizeof rule,
        "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='%s'",
        name);
    dbus_watch(b, rule);
}
const char *dbus_new_owner(const DBusMessage *m, const char *name) {
    if (m->kind != BUS_SIGNAL || !str_eq(m->member, "NameOwnerChanged")
        || !str_eq(m->sender, "org.freedesktop.DBus"))
        return NULL;
    BusReader r = dbus_body(m);
    bool ours = str_eq(read_text_value(&r), name);
    read_text_value(&r);
    const char *owner = read_text_value(&r);
    return ours && r.ok ? owner : NULL;
}
