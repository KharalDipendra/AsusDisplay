// The clipboard under Wayland: whoever copied last is asked to write the text into a pipe. We do both sides.
#include "wayland.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

enum { WAIT_MS = 1000 };

// What text is called, the best first.
static const char *const TEXT_TYPES[] = {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "TEXT", "STRING"};
enum { NOT_TEXT = COUNT(TEXT_TYPES) };

static char *owned;                                                   // our text while we own the clipboard
static u32 source;

typedef struct { u32 id; size_t type; } Offer;                        // type: place in TEXT_TYPES
static Offer current, announced;                                      // on the clipboard; and one whose use is not known yet

// ---------------------------------------------------------------- giving

// Waits, so that a pipe that nobody reads from cannot hold us up for ever.
static bool pipe_ready(int fd, short events) {
    struct pollfd p = {.fd = fd, .events = events};
    int n;
    do n = poll(&p, 1, WAIT_MS); while (n < 0 && errno == EINTR);
    return n > 0;
}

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

// Writing to a pipe that the reader has closed raises SIGPIPE, which would end the program. It is held back meanwhile and taken away.
static void give_text(int fd) {
    sigset_t pipe_only, before, waiting;
    sigemptyset(&pipe_only);
    sigaddset(&pipe_only, SIGPIPE);
    sigpending(&waiting);
    pthread_sigmask(SIG_BLOCK, &pipe_only, &before);
    if (owned) write_all(fd, owned, strlen(owned));
    while (!sigismember(&waiting, SIGPIPE) && sigtimedwait(&pipe_only, NULL, &(struct timespec){0}) < 0 && errno == EINTR) {}
    pthread_sigmask(SIG_SETMASK, &before, NULL);
}

static void drop_source(void) {
    if (source) wl_call(source, SOURCE_DESTROY);
    source = 0;
    free(owned);
    owned = NULL;
}

static void source_event(WlEvent *e) {
    enum { SEND = 1, CANCELLED = 2 };
    if (e->code == SEND) {
        int fd = wl_take_fd();
        if (fd < 0) return;
        if (e->object == source) give_text(fd);
        close(fd);
    } else if (e->code == CANCELLED && e->object == source) {         // someone else copied something
        drop_source();
    }
}

void wl_clipboard_set(const char *text) {
    drop_source();
    owned = strdup(text);
    if (!wl.data_device) return;                                      // at least for ourselves
    source = wl_new(WL_DATA_SOURCE);
    wl_call(wl.data_manager, DATA_MANAGER_CREATE_SOURCE, source);
    for (size_t i = 0; i < COUNT(TEXT_TYPES); i++) {
        wl_begin(source, SOURCE_OFFER);
        wl_put_text(TEXT_TYPES[i]);
        wl_end();
    }
    wl_call(wl.data_device, DEVICE_SET_SELECTION, source, wl_serials().key_or_button);
    wl_flush();
}

// ---------------------------------------------------------------- receiving

static void drop_offer(Offer *o) {
    if (o->id) wl_call(o->id, OFFER_DESTROY);
    *o = (Offer){.type = NOT_TEXT};
}

static void device_event(WlEvent *e) {
    enum { OFFER = 0, LEAVE = 2, DROP = 4, SELECTION = 5 };           // the others are about something being dragged over the window
    if (e->code == OFFER) {
        drop_offer(&announced);
        announced.id = wl_u32(e);
    } else if (e->code == LEAVE || e->code == DROP) {
        drop_offer(&announced);
    } else if (e->code == SELECTION) {
        drop_offer(&current);
        if (wl_u32(e) != announced.id) return;
        current = announced;
        announced = (Offer){.type = NOT_TEXT};
    }
}

static void offer_event(WlEvent *e) {
    enum { OFFER = 0 };
    if (e->code != OFFER || e->object != announced.id) return;
    const char *type = wl_text(e);
    for (size_t i = 0; i < announced.type; i++) if (str_eq(type, TEXT_TYPES[i])) announced.type = i;
}

void wl_clipboard_event(WlEvent *e) {
    if (e->kind == WL_DATA_SOURCE) source_event(e);
    if (e->kind == WL_DATA_DEVICE) device_event(e);
    if (e->kind == WL_DATA_OFFER) offer_event(e);
}

char *wl_clipboard_get(Arena *a) {
    enum { MOST = 64 << 20 };
    wl_handle_events();
    if (owned) return str_dup(a, owned);
    int ends[2];
    if (!current.id || current.type == NOT_TEXT || pipe2(ends, O_CLOEXEC)) return NULL;
    wl_begin(current.id, OFFER_RECEIVE);
    wl_put_text(TEXT_TYPES[current.type]);
    wl_put_fd(ends[1]);
    wl_end();
    wl_flush();
    close(ends[1]);
    Buf text = {.arena = a};
    bool complete = false;
    while (text.len < MOST && pipe_ready(ends[0], POLLIN)) {
        char part[16384];
        ssize_t n = read(ends[0], part, sizeof part);
        if (n < 0 && errno == EINTR) continue;
        complete = n == 0;
        if (n <= 0) break;
        buf_putn(&text, part, (size_t)n);
    }
    close(ends[0]);
    return complete ? utf8_clean(a, (const u8 *)buf_str(&text), text.len) : NULL;
}

void wl_clipboard_stop(void) {
    free(owned);
    owned = NULL;
    source = 0;
    current = announced = (Offer){.type = NOT_TEXT};
}
