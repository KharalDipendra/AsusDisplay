// The clipboard: whoever copied last is asked to write the text into a pipe. We do both sides.
//
// What was copied elsewhere is announced as an "offer" that lists the forms it comes in; then an
// event says whether the offer is the clipboard or something that is being dragged. What we copy is
// a "source", which the compositor asks for the text whenever someone pastes.
#include "wayland.h"
#include "base/buf.h"
#include "base/text.h"
#include "base/utf8.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

// What text is called, the best first.
static const char *const TEXT_TYPES[] = {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain",
                                         "TEXT", "STRING"};
enum { NOT_TEXT = COUNT(TEXT_TYPES) };

// Waits, but not for ever when nobody is at the other end of a pipe.
static bool pipe_ready(int fd, short events) {
    enum { PATIENCE_MS = 1000 };
    struct pollfd p = {.fd = fd, .events = events};
    int n;
    do
        n = poll(&p, 1, PATIENCE_MS);
    while (n < 0 && errno == EINTR);
    return n > 0;
}

// ---- giving

static void write_all(int fd, const char *text, size_t len) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    while (len && pipe_ready(fd, POLLOUT)) {
        ssize_t n = write(fd, text, len);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
        if (n <= 0) return;
        text += n;
        len -= (size_t)n;
    }
}

// Writing to a pipe that the reader has closed raises SIGPIPE, which would end the program. It is
// held back meanwhile and taken away.
static void write_without_sigpipe(int fd, const char *text) {
    sigset_t sigpipe, before, waiting;
    sigemptyset(&sigpipe);
    sigaddset(&sigpipe, SIGPIPE);
    sigpending(&waiting);
    pthread_sigmask(SIG_BLOCK, &sigpipe, &before);
    write_all(fd, text, strlen(text));
    if (!sigismember(&waiting, SIGPIPE)) {
        const struct timespec at_once = {0};
        while (sigtimedwait(&sigpipe, NULL, &at_once) < 0 && errno == EINTR) {
        }
    }
    pthread_sigmask(SIG_SETMASK, &before, NULL);
}

static void drop_source(void) {
    WaylandClipboard *c = &wayland.clipboard;
    if (c->source) wl_data_source_destroy(c->source);
    c->source = 0;
    free(c->owned);
    c->owned = NULL;
}

// Someone pastes our text, or copied something else.
static void source_event(WaylandEvent *e) {
    WaylandClipboard *c = &wayland.clipboard;
    if (e->opcode == WL_DATA_SOURCE_SEND) {
        int fd = event_take_fd();
        if (fd < 0) return;
        if (e->object == c->source && c->owned) write_without_sigpipe(fd, c->owned);
        close(fd);
    } else if (e->opcode == WL_DATA_SOURCE_CANCELLED && e->object == c->source) {
        drop_source();
    }
}

void wayland_clipboard_set(const char *text) {
    WaylandClipboard *c = &wayland.clipboard;
    drop_source();
    c->owned = strdup(text);
    // Then it is at least there for ourselves.
    if (!c->device) return;
    c->source = wl_data_device_manager_create_data_source(wayland.globals.data_device_manager);
    for (size_t i = 0; i < COUNT(TEXT_TYPES); i++)
        wl_data_source_offer(c->source, TEXT_TYPES[i]);
    wl_data_device_set_selection(c->device, c->source, wayland.input_serial);
    wayland_flush();
}

// ---- receiving

static void drop_offer(WaylandOffer *offer) {
    if (offer->id) wl_data_offer_destroy(offer->id);
    *offer = (WaylandOffer){.type = NOT_TEXT};
}

static void device_event(WaylandEvent *e) {
    WaylandClipboard *c = &wayland.clipboard;
    switch (e->opcode) {
    case WL_DATA_DEVICE_DATA_OFFER:
        drop_offer(&c->announced);
        c->announced.id = event_uint(e);
        break;
    // It was about something that was dragged over the window.
    case WL_DATA_DEVICE_LEAVE:
    case WL_DATA_DEVICE_DROP: drop_offer(&c->announced); break;
    case WL_DATA_DEVICE_SELECTION:
        drop_offer(&c->current);
        if (event_uint(e) != c->announced.id) return;
        c->current = c->announced;
        c->announced = (WaylandOffer){.type = NOT_TEXT};
        break;
    default: break;
    }
}

static void offer_event(WaylandEvent *e) {
    WaylandOffer *offer = &wayland.clipboard.announced;
    if (e->opcode != WL_DATA_OFFER_OFFER || e->object != offer->id) return;
    const char *type = event_string(e);
    for (size_t i = 0; i < offer->type; i++)
        if (str_eq(type, TEXT_TYPES[i])) offer->type = i;
}

// NULL when it takes too long or is too much.
static char *read_all(Arena *a, int fd) {
    enum { MOST = 64 << 20 };
    Buf text = {.arena = a};
    while (text.len < MOST && pipe_ready(fd, POLLIN)) {
        char part[16384];
        ssize_t n = read(fd, part, sizeof part);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return NULL;
        if (n == 0) return utf8_clean(a, (const u8 *)buf_str(&text), text.len);
        buf_putn(&text, part, (size_t)n);
    }
    return NULL;
}

char *wayland_clipboard_get(Arena *a) {
    const WaylandClipboard *c = &wayland.clipboard;
    wayland_handle_events();
    if (c->owned) return str_dup(a, c->owned);
    int ends[2];
    if (!c->current.id || c->current.type == NOT_TEXT || pipe2(ends, O_CLOEXEC)) return NULL;
    wl_data_offer_receive(c->current.id, TEXT_TYPES[c->current.type], ends[1]);
    wayland_flush();
    // The end that the other program writes to has to be the only one.
    close(ends[1]);
    char *text = read_all(a, ends[0]);
    close(ends[0]);
    return text;
}

// ---- the rest

void wayland_clipboard_event(WaylandEvent *e) {
    if (e->interface == WL_DATA_SOURCE) source_event(e);
    if (e->interface == WL_DATA_DEVICE) device_event(e);
    if (e->interface == WL_DATA_OFFER) offer_event(e);
}

void wayland_clipboard_start(void) {
    const WaylandGlobals *g = &wayland.globals;
    WaylandClipboard *c = &wayland.clipboard;
    c->current = c->announced = (WaylandOffer){.type = NOT_TEXT};
    if (g->data_device_manager && g->seat)
        c->device = wl_data_device_manager_get_data_device(g->data_device_manager, g->seat);
}

void wayland_clipboard_stop(void) {
    free(wayland.clipboard.owned);
    wayland.clipboard = (WaylandClipboard){0};
}
