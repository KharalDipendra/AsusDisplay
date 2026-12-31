// What the window tells the window manager and the launcher about itself.
#include "x11.h"
#include "base/types.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// Under a window's own name, with the kinds of values that properties hold.
static void set_string(u32 property, u32 type, const char *text) {
    x_change_property_text(x11.window.id, property, type, text, strlen(text));
}

static void set_words(u32 property, u32 type, const u32 *words, size_t count) {
    x_change_property_words(x11.window.id, property, type, words, count);
}

void x11_set_size_hints(void) {
    enum { PROGRAM_SIZE = 8, PROGRAM_MIN_SIZE = 16 };
    const Window *w = &desktop.window;
    struct {
        u32 flags;
        // Where the window should be is for the window manager to say.
        i32 x, y;
        i32 width, height, min_width, min_height;
        // The largest size, steps, proportions and gravity: no wish.
        u32 unused[11];
    } hints = {.flags = PROGRAM_SIZE | PROGRAM_MIN_SIZE,
               .width = w->width,
               .height = w->height,
               .min_width = to_pixels(w->min_width, w->scale),
               .min_height = to_pixels(w->min_height, w->scale)};
    set_words(ATOM_WM_NORMAL_HINTS, ATOM_WM_SIZE_HINTS, (const u32 *)&hints, sizeof hints / 4);
}

static void set_identity(void) {
    // The name of this window and then of its kind, each with its NUL.
    char class[2 * sizeof desktop.app_id];
    size_t len = strlen(desktop.app_id) + 1;
    memcpy(class, desktop.app_id, len);
    memcpy(class + len, desktop.app_id, len);
    x_change_property_text(x11.window.id, ATOM_WM_CLASS, ATOM_STRING, class, 2 * len);

    const char *title = desktop.window.title;
    set_string(ATOM_WM_NAME, atom(A_UTF8_STRING), title);
    set_string(atom(A_NET_WM_NAME), atom(A_UTF8_STRING), title);

    // Which launch from a menu this window is the answer to.
    if (*desktop.startup_id)
        set_string(atom(A_NET_STARTUP_ID), atom(A_UTF8_STRING), desktop.startup_id);

    // Lets the window manager end us when we no longer answer.
    char host[256] = "";
    gethostname(host, sizeof host - 1);
    u32 pid = (u32)getpid();
    set_string(ATOM_WM_CLIENT_MACHINE, ATOM_STRING, host);
    set_words(atom(A_NET_WM_PID), ATOM_CARDINAL, &pid, 1);

    u32 type = atom(A_NET_WM_WINDOW_TYPE_NORMAL);
    set_words(atom(A_NET_WM_WINDOW_TYPE), ATOM_ATOM, &type, 1);
}

static void set_behaviour(void) {
    // Motif's way to say that the program draws the frame, which all window managers know: flags,
    // functions, decorations, input mode and status.
    enum { MWM_HINTS_DECORATIONS = 2, NO_DECORATIONS = 0 };
    const u32 motif_hints[5] = {MWM_HINTS_DECORATIONS, 0, NO_DECORATIONS};
    set_words(atom(A_MOTIF_WM_HINTS), atom(A_MOTIF_WM_HINTS), motif_hints, COUNT(motif_hints));

    // Flags, then whether we want the keyboard; the rest is about icons.
    enum { INPUT_HINT = 1 };
    const u32 wm_hints[9] = {INPUT_HINT, true};
    set_words(ATOM_WM_HINTS, ATOM_WM_HINTS, wm_hints, COUNT(wm_hints));

    // Which messages we understand; the last one only with the counter that goes with it.
    const u32 protocols[] = {atom(A_WM_DELETE_WINDOW), atom(A_NET_WM_PING),
                             atom(A_NET_WM_SYNC_REQUEST)};
    const u32 *counter = &x11.window.sync.counter;
    set_words(atom(A_WM_PROTOCOLS), ATOM_ATOM, protocols, *counter ? 3 : 2);
    if (*counter) set_words(atom(A_NET_WM_SYNC_REQUEST_COUNTER), ATOM_CARDINAL, counter, 1);
}

void x11_set_hints(void) {
    set_identity();
    set_behaviour();
    x11_set_size_hints();
}

// The message is text of any length, cut into pieces that fit an event.
void x11_finish_startup(void) {
    if (!*desktop.startup_id) return;
    char text[512];
    snprintf(text, sizeof text, "remove: ID=%s", desktop.startup_id);
    XClientMessageEvent e = {.type = X_CLIENT_MESSAGE, .format = 8, .window = x11.window.id};
    size_t len = strlen(text) + 1;
    for (size_t at = 0; at < len; at += sizeof e.data.b) {
        e.message_type = atom(at ? A_NET_STARTUP_INFO : A_NET_STARTUP_INFO_BEGIN);
        memset(e.data.b, 0, sizeof e.data.b);
        memcpy(e.data.b, text + at, MIN(len - at, sizeof e.data.b));
        x_send_event(x11.screen.root, WANT_PROPERTIES, &e);
    }
    *desktop.startup_id = 0;
}
