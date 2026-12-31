// Getting through to the X server: which one $DISPLAY means, the password from the Xauthority file,
// and the greeting in which the server describes itself and its screens.
#include "requests.h"
#include "x11.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/text.h"
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

// ---- the display's name: "host:display.screen", where no host means this machine

typedef struct {
    char host[256];
    int display, screen;
} DisplayName;

static bool parse_display(const char *text, DisplayName *out, Err *err) {
    // Whatever comes before a slash names a kind of connection.
    const char *slash = strrchr(text, '/'), *name = slash ? slash + 1 : text;
    const char *colon = strrchr(name, ':');
    if (!colon || (size_t)(colon - name) >= sizeof out->host
        || sscanf(colon + 1, "%d.%d", &out->display, &out->screen) < 1 || out->display < 0)
        return fail(err, "Bad DISPLAY: %s", text);

    size_t len = (size_t)(colon - name);
    bool bracketed = len > 2 && name[0] == '[' && name[len - 1] == ']'; // [::1]:0
    if (bracketed) {
        name++;
        len -= 2;
    }
    memcpy(out->host, name, len);
    out->host[len] = 0;
    if (str_eq(out->host, "unix")) out->host[0] = 0;
    return true;
}

// ---- connecting

static int connect_unix(const struct sockaddr_un *address, size_t path_len) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    socklen_t len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + path_len);
    if (connect(fd, (const struct sockaddr *)address, len) == 0) return fd;
    close(fd);
    return -1;
}

static int connect_local(int display) {
    char path[64];
    size_t len = (size_t)snprintf(path, sizeof path, "/tmp/.X11-unix/X%d", display);
    // The abstract socket first, whose name starts with a NUL: it is there even when /tmp is a
    // private one.
    struct sockaddr_un abstract = {.sun_family = AF_UNIX}, file = {.sun_family = AF_UNIX};
    memcpy(abstract.sun_path + 1, path, len);
    memcpy(file.sun_path, path, len);
    int fd = connect_unix(&abstract, len + 1);
    return fd >= 0 ? fd : connect_unix(&file, len);
}

static int connect_tcp(const DisplayName *d) {
    enum { FIRST_PORT = 6000 };
    char port[16];
    snprintf(port, sizeof port, "%d", FIRST_PORT + d->display);
    struct addrinfo *list, hints = {.ai_socktype = SOCK_STREAM};
    if (getaddrinfo(d->host, port, &hints, &list)) {
        errno = EHOSTUNREACH; // it reports errors in its own numbers
        return -1;
    }
    int fd = -1;
    for (struct addrinfo *a = list; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (fd >= 0 && connect(fd, a->ai_addr, a->ai_addrlen)) {
            close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(list);
    return fd;
}

// ---- the password, called a cookie, from the Xauthority file
// The file is a list of entries: a family of addresses, then four fields, each with its length in
// front. All numbers are big-endian.

static const char COOKIE[] = "MIT-MAGIC-COOKIE-1";

typedef struct {
    int family;
    Bytes address, display, name, data;
} AuthEntry;

static bool take_big16(Bytes *file, size_t *out) {
    if (file->len < 2) return false;
    *out = (size_t)file->ptr[0] << 8 | file->ptr[1];
    file->ptr += 2;
    file->len -= 2;
    return true;
}

static bool take_auth_field(Bytes *file, Bytes *out) {
    size_t n;
    if (!take_big16(file, &n) || file->len < n) return false;
    *out = (Bytes){file->ptr, n};
    file->ptr += n;
    file->len -= n;
    return true;
}

static bool take_auth_entry(Bytes *file, AuthEntry *out) {
    size_t family;
    if (!take_big16(file, &family)) return false;
    out->family = (int)family;
    return take_auth_field(file, &out->address) && take_auth_field(file, &out->display)
           && take_auth_field(file, &out->name) && take_auth_field(file, &out->data);
}

static bool bytes_are(Bytes b, const void *data, size_t len) {
    return b.len == len && memcmp(b.ptr, data, len) == 0;
}

// Whether an entry is for the machine we are connected to. Local and loopback displays are filed
// under the host's name.
static bool auth_matches(const AuthEntry *entry) {
    enum { FAMILY_INTERNET = 0, FAMILY_INTERNET6 = 6, FAMILY_LOCAL = 256, FAMILY_WILD = 65535 };
    union {
        struct sockaddr any;
        struct sockaddr_in6 v6;
        struct sockaddr_in v4;
        struct sockaddr_un local;
    } peer = {0};
    socklen_t len = sizeof peer;
    getpeername(x11.connection.fd, &peer.any, &len);
    bool v4 = peer.any.sa_family == AF_INET, v6 = peer.any.sa_family == AF_INET6;
    const u8 *ip4 = (const u8 *)&peer.v4.sin_addr;
    const struct in6_addr *ip6 = &peer.v6.sin6_addr;

    switch (entry->family) {
    case FAMILY_WILD: return true;
    case FAMILY_INTERNET: return v4 && bytes_are(entry->address, ip4, 4);
    case FAMILY_INTERNET6: return v6 && bytes_are(entry->address, ip6, 16);
    case FAMILY_LOCAL: {
        bool loopback = (v4 && ip4[0] == 127) || (v6 && IN6_IS_ADDR_LOOPBACK(ip6));
        if ((v4 || v6) && !loopback) return false;
        char host[256] = "";
        gethostname(host, sizeof host - 1);
        return bytes_are(entry->address, host, strlen(host));
    }
    default: return false;
    }
}

static Bytes find_cookie(Arena *a, int display) {
    const char *home = env_get(a, "HOME"), *path = env_get(a, "XAUTHORITY");
    Bytes file;
    if (!path && home) path = path_join(a, home, ".Xauthority");
    if (!path || !read_bytes(a, path, &file, NULL)) return (Bytes){0};

    char number[16];
    snprintf(number, sizeof number, "%d", display);
    for (AuthEntry entry; take_auth_entry(&file, &entry);) {
        bool ours = entry.display.len == 0 || bytes_are(entry.display, number, strlen(number));
        if (ours && bytes_are(entry.name, COOKIE, strlen(COOKIE)) && auth_matches(&entry))
            return entry.data;
    }
    return (Bytes){0};
}

// ---- the greeting

// Sent in front of everything else, followed by the name and the data, each padded.
typedef struct {
    u8 byte_order, unused;
    u16 major_version, minor_version;
    u16 authorization_name_len, authorization_data_len, unused2;
} ConnectionRequest;

typedef struct {
    u8 success, reason_len;
    u16 major_version, minor_version, additional_words;
} ConnectionAnswer;
// Follows the answer when it says that we may go on. Then come the server's vendor and the formats
// of pixmaps, and then the screens.
typedef struct {
    u32 release_number, resource_id_base, resource_id_mask, motion_buffer_size;
    u16 vendor_len, maximum_request_words;
    u8 screens, formats;
    u8 image_byte_order, bitmap_bit_order, bitmap_scanline_unit, bitmap_scanline_pad;
    u8 min_keycode, max_keycode, unused[4];
} ConnectionSetup;
enum { FORMAT_SIZE = 8 };

// A screen, followed by its depths; each depth is followed by its visuals.
typedef struct {
    u32 root, default_colormap, white_pixel, black_pixel, current_input_masks;
    u16 width, height, width_mm, height_mm, min_installed_maps, max_installed_maps;
    u32 root_visual;
    u8 backing_stores, save_unders, root_depth, depths;
} ScreenSetup;
typedef struct {
    u8 depth, unused;
    u16 visuals;
    u32 unused2;
} DepthSetup;
// How the pixels of a window say their colour.
typedef struct {
    u32 id;
    u8 class, bits_per_rgb_value;
    u16 colormap_entries;
    u32 red_mask, green_mask, blue_mask, unused;
} VisualSetup;

// What is left to read. The pieces come from everywhere in the greeting, so they are copied out.
typedef struct {
    const u8 *at;
    size_t left;
} Setup;

static bool skip_setup(Setup *s, size_t len) {
    if (s->left < len) return false;
    s->at += len;
    s->left -= len;
    return true;
}

static bool take_setup(Setup *s, void *out, size_t len) {
    if (s->left < len) return false;
    memcpy(out, s->at, len);
    return skip_setup(s, len);
}

// We draw 0xRRGGBB and use a visual that takes it as it is: one without transparency if there is
// one, else one with.
static void consider_visual(XScreen *screen, int depth, const VisualSetup *v) {
    enum { TRUE_COLOR = 4 };
    bool plain = v->class == TRUE_COLOR && v->red_mask == 0xFF0000 && v->green_mask == 0xFF00
                 && v->blue_mask == 0xFF;
    if (!plain) return;
    if (depth == 32 && !screen->argb_visual) screen->argb_visual = v->id;
    if (depth == 24 && (!screen->rgb_visual || v->id == screen->root_visual))
        screen->rgb_visual = v->id;
}

static bool read_screen(Setup *s, XScreen *out) {
    ScreenSetup screen;
    if (!take_setup(s, &screen, sizeof screen)) return false;
    *out = (XScreen){.root = screen.root,
                     .root_visual = screen.root_visual,
                     .width = screen.width,
                     .height = screen.height};
    for (int i = 0; i < screen.depths; i++) {
        DepthSetup depth;
        if (!take_setup(s, &depth, sizeof depth)) return false;
        for (int n = 0; n < depth.visuals; n++) {
            VisualSetup visual;
            if (!take_setup(s, &visual, sizeof visual)) return false;
            consider_visual(out, depth.depth, &visual);
        }
    }
    return true;
}

static bool read_setup(Setup s, int wanted_screen, Err *err) {
    ConnectionSetup setup;
    if (!take_setup(&s, &setup, sizeof setup) || !skip_setup(&s, padded(setup.vendor_len))
        || !skip_setup(&s, setup.formats * (size_t)FORMAT_SIZE))
        return fail(err, "The X server sent a short greeting");
    x11.connection.id_base = setup.resource_id_base;
    x11.connection.id_mask = setup.resource_id_mask;
    x11.connection.max_request = (size_t)setup.maximum_request_words * 4;

    if (wanted_screen >= setup.screens) wanted_screen = 0;
    for (int i = 0; i < setup.screens; i++) {
        XScreen screen;
        if (!read_screen(&s, &screen)) return fail(err, "The X server sent a short greeting");
        if (i == wanted_screen) x11.screen = screen;
    }
    return x11.screen.root ? true : fail(err, "The X server has no screen");
}

static void send_connection_request(Bytes cookie) {
    XConnection *c = &x11.connection;
    size_t name_len = cookie.len ? strlen(COOKIE) : 0;
    ConnectionRequest request = {.byte_order = 'l', // little-endian
                                 .major_version = 11,
                                 .authorization_name_len = (u16)name_len,
                                 .authorization_data_len = (u16)cookie.len};
    c->out_len = sizeof request + padded(name_len) + padded(cookie.len);
    memset(c->out, 0, c->out_len);
    memcpy(c->out, &request, sizeof request);
    memcpy(c->out + sizeof request, COOKIE, name_len);
    if (cookie.len) memcpy(c->out + sizeof request + padded(name_len), cookie.ptr, cookie.len);
}

static bool read_exactly(size_t len) {
    XConnection *c = &x11.connection;
    while (c->in.end - c->in.start < len)
        if (!x_receive(len, true)) return false;
    return true;
}

static bool greet(Bytes cookie, int wanted_screen, Err *err) {
    enum { LONGEST_COOKIE = 255, SUCCESS = 1 };
    if (cookie.len > LONGEST_COOKIE) return fail(err, "The Xauthority file is damaged");
    send_connection_request(cookie);

    ByteQueue *in = &x11.connection.in;
    ConnectionAnswer answer;
    if (!read_exactly(sizeof answer)) return fail(err, "The X server closed the connection");
    memcpy(&answer, in->at, sizeof answer);
    size_t rest = answer.additional_words * (size_t)4;
    if (!read_exactly(sizeof answer + rest)) return fail(err, "The X server closed the connection");
    const u8 *body = in->at + sizeof answer;
    if (answer.success != SUCCESS)
        return fail(err, "The X server refused the connection: %.*s",
                    (int)MIN(rest, (size_t)answer.reason_len), (const char *)body);
    bool ok = read_setup((Setup){body, rest}, wanted_screen, err);
    in->start += sizeof answer + rest;
    return ok;
}

static void enable_big_requests(void) {
    enum { BIG_REQUESTS_ENABLE = 0 };
    XExtension big_requests = x_query_extension("BIG-REQUESTS");
    if (!big_requests.major) return;
    const struct {
        X_REPLY_HEADER;
        u32 maximum_request_words;
    } *reply = x_reply(x_call(big_requests.major, BIG_REQUESTS_ENABLE), sizeof *reply, NULL);
    if (reply) x11.connection.max_request = (size_t)reply->maximum_request_words * 4;
}

bool x_open(Err *err) {
    XConnection *c = &x11.connection;
    *c = (XConnection){.fd = -1, .fd_to_send = -1, .dead = true};
    x11.screen = (XScreen){0};
    const char *display = getenv("DISPLAY");
    DisplayName name = {0};
    if (str_empty(display)) return fail(err, "DISPLAY is not set");
    if (!parse_display(display, &name, err)) return false;

    c->local = !name.host[0];
    c->fd = c->local ? connect_local(name.display) : connect_tcp(&name);
    if (c->fd < 0)
        return fail(err, "Cannot connect to the X server at %s: %s", display, strerror(errno));
    c->dead = false;
    Arena a = {0};
    bool ok = greet(find_cookie(&a, name.display), MAX(name.screen, 0), err);
    arena_release(&a);
    if (ok)
        enable_big_requests();
    else
        x_close();
    return ok;
}
