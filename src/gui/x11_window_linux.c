// The app's window under X11, without a frame from the window manager, which is asked for everything else: moving, resizing,
// maximising and bringing to the front all go through the messages of the "Extended Window Manager Hints".
#include "desktop_linux.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static u32 atom(AtomIndex i) { return desktop.atom[i]; }
static int to_pixels(int points, float scale) { return (int)((float)points * scale + 0.5f); }

// ---------------------------------------------------------------- hints for the window manager

static void set_size_hints(void) {
    enum { USER_POSITION = 1, PROGRAM_POSITION = 4, PROGRAM_SIZE = 8, MIN_SIZE = 16 };
    const Window *w = &the_window;
    u32 hints[18] = {PROGRAM_SIZE | MIN_SIZE | (w->placed ? USER_POSITION | PROGRAM_POSITION : 0), (u32)w->x, (u32)w->y, (u32)w->width, (u32)w->height,
                     (u32)to_pixels(w->min_width, w->scale), (u32)to_pixels(w->min_height, w->scale)};
    x11_set_words(&desktop.x, w->id, ATOM_WM_NORMAL_HINTS, ATOM_WM_SIZE_HINTS, hints, COUNT(hints));
}

static void set_identity(void) {
    X11 *x = &desktop.x;
    const Window *w = &the_window;
    char class[2 * sizeof desktop.app_id + 2] = "";
    size_t n = strlen(desktop.app_id) + 1;
    memcpy(class, desktop.app_id, n);                                 // the instance name, then the class
    memcpy(class + n, desktop.app_id, n);
    char host[256] = "";
    gethostname(host, sizeof host - 1);
    u32 pid = (u32)getpid(), type = atom(A_NET_WM_WINDOW_TYPE_NORMAL);
    x11_set_property(x, w->id, ATOM_WM_CLASS, ATOM_STRING, 8, class, 2 * n);
    x11_set_property(x, w->id, ATOM_WM_NAME, atom(A_UTF8_STRING), 8, w->title, strlen(w->title));
    x11_set_property(x, w->id, atom(A_NET_WM_NAME), atom(A_UTF8_STRING), 8, w->title, strlen(w->title));
    x11_set_property(x, w->id, ATOM_WM_CLIENT_MACHINE, ATOM_STRING, 8, host, strlen(host));
    x11_set_words(x, w->id, atom(A_NET_WM_PID), ATOM_CARDINAL, &pid, 1);
    x11_set_words(x, w->id, atom(A_NET_WM_WINDOW_TYPE), ATOM_ATOM, &type, 1);
}

static void set_behaviour(void) {
    enum { MOTIF_DECORATIONS = 2, WM_INPUT = 1 };
    X11 *x = &desktop.x;
    Window *w = &the_window;
    const u32 no_frame[5] = {MOTIF_DECORATIONS}, takes_keys[9] = {WM_INPUT, 1};
    const u32 protocols[] = {atom(A_WM_DELETE_WINDOW), atom(A_NET_WM_PING), atom(A_NET_WM_SYNC_REQUEST)};
    x11_set_words(x, w->id, atom(A_MOTIF_WM_HINTS), atom(A_MOTIF_WM_HINTS), no_frame, COUNT(no_frame));
    x11_set_words(x, w->id, ATOM_WM_HINTS, ATOM_WM_HINTS, takes_keys, COUNT(takes_keys));
    x11_set_words(x, w->id, atom(A_WM_PROTOCOLS), ATOM_ATOM, protocols, desktop.sync.major ? 3 : 2);
    if (!desktop.sync.major) return;
    enum { SYNC_INITIALIZE = 0, SYNC_CREATE_COUNTER = 2 };
    w->sync_counter = x11_new_id(x);
    x11_call(x, desktop.sync.major, SYNC_INITIALIZE, 3);
    x11_call(x, desktop.sync.major, SYNC_CREATE_COUNTER, w->sync_counter, 0, 0);
    x11_set_words(x, w->id, atom(A_NET_WM_SYNC_REQUEST_COUNTER), ATOM_CARDINAL, &w->sync_counter, 1);
}

// The launcher shows a busy pointer until it hears that the window is there.
static void finish_startup(void) {
    enum { PROPERTY_CHANGE = 1 << 22, PIECE = 20 };
    const char *id = getenv("DESKTOP_STARTUP_ID");
    if (str_empty(id)) return;
    X11 *x = &desktop.x;
    char text[512];
    size_t len = (size_t)CLAMP(snprintf(text, sizeof text, "remove: ID=%s", id), 0, (int)sizeof text - 1) + 1;
    for (size_t at = 0; at < len; at += PIECE) {
        u32 message[8] = {X_CLIENT_MESSAGE | 8 << 8, the_window.id, atom(at ? A_NET_STARTUP_INFO : A_NET_STARTUP_INFO_BEGIN)};
        memcpy(message + 3, text + at, MIN(len - at, (size_t)PIECE));
        x11_send(x, X_SEND_EVENT, 0, X11_WORDS(x->root, PROPERTY_CHANGE), message, sizeof message);
    }
    unsetenv("DESKTOP_STARTUP_ID");                                   // programs we start are not that launch
}

// ---------------------------------------------------------------- opening and closing

static void create(void) {
    enum { BORDER = 1 << 3, BIT_GRAVITY = 1 << 4, EVENT_MASK = 1 << 11, COLORMAP = 1 << 13, INPUT_OUTPUT = 1, NORTH_WEST = 1 };
    enum { KEYS = 3, BUTTONS = 12, CROSSING = 48, MOTION = 64, EXPOSURE = 1 << 15, STRUCTURE = 1 << 17, FOCUS = 1 << 21, PROPERTY = 1 << 22 };
    X11 *x = &desktop.x;
    Window *w = &the_window;
    u32 visual = x->rgb_visual ? x->rgb_visual : x->argb_visual;
    w->depth = x->rgb_visual ? 24 : 32;
    w->id = x11_new_id(x);
    w->gc = x11_new_id(x);
    w->colormap = x11_new_id(x);
    int left = MAX((x->root_width - w->width) / 2, 0), top = MAX((x->root_height - w->height) / 2, 0);
    x11_call(x, X_CREATE_COLORMAP, 0, w->colormap, x->root, visual);
    x11_call(x, X_CREATE_WINDOW, (u8)w->depth, w->id, x->root, x11_pair(left, top), x11_pair(w->width, w->height), x11_pair(0, INPUT_OUTPUT), visual,
             BORDER | BIT_GRAVITY | EVENT_MASK | COLORMAP, 0, NORTH_WEST,
             KEYS | BUTTONS | CROSSING | MOTION | EXPOSURE | STRUCTURE | FOCUS | PROPERTY, w->colormap);
    x11_call(x, X_CREATE_GC, 0, w->gc, w->id, 0);
}

bool x_window_open(Window *w, Err *err) {
    X11 *x = &desktop.x;
    if (!x->rgb_visual && !x->argb_visual) return fail(err, "The X server has no 24-bit colour");
    w->scale = desktop.settings.scale;
    w->asked_width = w->width = to_pixels(w->want_width, w->scale);
    w->asked_height = w->height = to_pixels(w->want_height, w->scale);
    create();
    set_identity();
    set_behaviour();
    set_size_hints();
    x_input_start(w->id);
    push_event((Event){.kind = EV_RESIZE, .w = w->width, .h = w->height, .scale = w->scale});
    return true;
}

static void free_cursors(Window *w) {
    for (int c = 0; c < CURSOR_COUNT; c++) if (w->cursors[c]) x11_call(&desktop.x, X_FREE_CURSOR, 0, w->cursors[c]);
    memset(w->cursors, 0, sizeof w->cursors);
}

void x_window_close(Window *w) {
    enum { SYNC_DESTROY_COUNTER = 6, FREE_COLORMAP = 79 };
    X11 *x = &desktop.x;
    picture_free(&w->picture);
    free_cursors(w);
    if (w->sync_counter) x11_call(x, desktop.sync.major, SYNC_DESTROY_COUNTER, w->sync_counter);
    x11_call(x, X_FREE_GC, 0, w->gc);
    x11_call(x, X_DESTROY_WINDOW, 0, w->id);
    x11_call(x, FREE_COLORMAP, 0, w->colormap);
    x11_flush(x);
}

// ---------------------------------------------------------------- what the app asks

void x_window_show(Window *w) {
    enum { FROM_PAGER = 2 };                                          // the person asked for it: not to be held back as focus stealing
    X11 *x = &desktop.x;
    if (!w->visible) {
        const u32 maximized[] = {atom(A_NET_WM_STATE_MAXIMIZED_VERT), atom(A_NET_WM_STATE_MAXIMIZED_HORZ)};
        if (w->maximized) x11_set_words(x, w->id, atom(A_NET_WM_STATE), ATOM_ATOM, maximized, COUNT(maximized));  // forgotten when it was hidden
        const char *startup = getenv("DESKTOP_STARTUP_ID");
        if (!str_empty(startup)) x11_set_property(x, w->id, atom(A_NET_STARTUP_ID), atom(A_UTF8_STRING), 8, startup, strlen(startup));
        x11_call(x, X_MAP_WINDOW, 0, w->id);
        w->visible = true;
        push_event((Event){.kind = EV_STATE});
        finish_startup();
    } else {
        x11_call(x, X_MAP_WINDOW, 0, w->id);                          // brings it back when minimised
    }
    ask_manager(A_NET_ACTIVE_WINDOW, w->id, (const u32[5]){FROM_PAGER, desktop.time});
    x11_flush(x);
}

static void remember_place(Window *w) {
    enum { TRANSLATE_COORDINATES = 40 };
    X11 *x = &desktop.x;
    const u8 *r = w->maximized || w->minimized ? NULL : x11_reply(x, x11_call(x, TRANSLATE_COORDINATES, 0, w->id, x->root, 0), NULL);
    if (!r) return;
    w->x = (i16)get16(r + 12);
    w->y = (i16)get16(r + 14);
    w->placed = true;
    set_size_hints();
    x11_call(x, X_CONFIGURE_WINDOW, 0, w->id, 3 /* x and y */, (u32)w->x, (u32)w->y);
}

void x_window_hide(Window *w) {
    enum { SUBSTRUCTURE_NOTIFY_AND_REDIRECT = 1 << 19 | 1 << 20 };
    X11 *x = &desktop.x;
    if (!w->visible) return;
    w->visible = w->focused = w->minimized = false;
    x11_call(x, X_UNMAP_WINDOW, 0, w->id);
    // A minimised window is unmapped already, so the manager is told as well.
    x11_call(x, X_SEND_EVENT, 0, x->root, SUBSTRUCTURE_NOTIFY_AND_REDIRECT, X_UNMAP_NOTIFY, x->root, w->id, 0, 0, 0, 0, 0);
    remember_place(w);
    x11_flush(x);
    push_event((Event){.kind = EV_STATE});
}

void x_window_minimize(Window *w) {
    enum { ICONIC = 3 };
    ask_manager(A_WM_CHANGE_STATE, w->id, (const u32[5]){ICONIC});
    x11_flush(&desktop.x);
}

void x_window_toggle_maximize(Window *w) {
    enum { TOGGLE = 2, FROM_APPLICATION = 1 };
    const u32 change[5] = {TOGGLE, atom(A_NET_WM_STATE_MAXIMIZED_VERT), atom(A_NET_WM_STATE_MAXIMIZED_HORZ), FROM_APPLICATION};
    ask_manager(A_NET_WM_STATE, w->id, change);
    x11_flush(&desktop.x);
}

// The window manager can only take over the drag after we let go of the mouse. It also keeps the release of the button to itself.
static void hand_over_drag(Window *w, u32 direction) {
    enum { FROM_APPLICATION = 1 };
    Press p = x_last_press();
    x11_call(&desktop.x, X_UNGRAB_POINTER, 0, 0);
    ask_manager(A_NET_WM_MOVERESIZE, w->id, (const u32[5]){(u32)p.root_x, (u32)p.root_y, direction, (u32)p.button, FROM_APPLICATION});
    x11_flush(&desktop.x);
    push_event((Event){.kind = EV_MOUSE_UP, .x = p.x, .y = p.y, .button = p.button});
}
void x_window_start_move(Window *w) { hand_over_drag(w, 8); }
void x_window_start_resize(Window *w, Edge edge) {
    static const u8 directions[] = {[EDGE_TOP_LEFT] = 0, [EDGE_TOP] = 1, [EDGE_TOP_RIGHT] = 2, [EDGE_RIGHT] = 3, [EDGE_BOTTOM_RIGHT] = 4,
                                    [EDGE_BOTTOM] = 5, [EDGE_BOTTOM_LEFT] = 6, [EDGE_LEFT] = 7};
    if (edge != EDGE_NONE) hand_over_drag(w, directions[edge]);
}

void x_window_set_cursor(Window *w, Cursor c) {
    enum { CURSOR_ATTRIBUTE = 1 << 14 };
    if (!w->cursors[c]) w->cursors[c] = x_cursor_make(c);
    x11_call(&desktop.x, X_CHANGE_WINDOW, 0, w->id, CURSOR_ATTRIBUTE, w->cursors[c]);
    x11_flush(&desktop.x);
}

void x_window_set_icon(Window *w, const u32 *argb, int width, int height) {
    size_t pixels = (size_t)width * (size_t)height;
    if (pixels * 4 + 64 > desktop.x.max_request) return;
    Arena a = {0};
    u32 *data = NEW_ARRAY(&a, u32, pixels + 2);
    data[0] = (u32)width;
    data[1] = (u32)height;
    memcpy(data + 2, argb, pixels * 4);
    x11_set_words(&desktop.x, w->id, atom(A_NET_WM_ICON), ATOM_CARDINAL, data, pixels + 2);
    arena_release(&a);
}

// ---------------------------------------------------------------- the picture

void x_window_apply_size(int width, int height) {
    Window *w = &the_window;
    if (!w->id) return;
    bool changed = width != w->picture.width || height != w->picture.height;
    w->width = width;
    w->height = height;
    if (!changed) return;
    picture_resize(&w->picture, width, height);
    w->drawn = false;
}

u32 *x_window_pixels(Window *w, int *stride) {
    if (!w->picture.pixels) x_window_apply_size(w->width, w->height);
    x11_wait_done(&desktop.x, w->picture.last_present);
    *stride = w->picture.stride;
    return w->picture.pixels;
}

// The window manager waits for this before it shows the next size, so that the frame and the picture grow together.
static void confirm_size(Window *w) {
    enum { SYNC_SET_COUNTER = 3 };
    if (w->sync_wanted) x11_call(&desktop.x, desktop.sync.major, SYNC_SET_COUNTER, w->sync_counter, w->sync_high, w->sync_low);
    w->sync_wanted = false;
}

void x_window_present(Window *w, const Rect *changed, size_t count) {
    if (!w->picture.pixels) return;
    w->drawn = true;
    confirm_size(w);
    picture_present(&w->picture, w->id, w->gc, w->depth, changed, count);
}

// ---------------------------------------------------------------- events

static void read_state(Window *w) {
    X11Property p = x11_get_property(&desktop.x, w->id, atom(A_NET_WM_STATE), false);
    bool vertical = false, horizontal = false, hidden = false;
    for (size_t i = 0; p.format == 32 && i + 4 <= p.len; i += 4) {
        u32 state = get32(p.data + i);
        if (state == atom(A_NET_WM_STATE_MAXIMIZED_VERT)) vertical = true;
        if (state == atom(A_NET_WM_STATE_MAXIMIZED_HORZ)) horizontal = true;
        if (state == atom(A_NET_WM_STATE_HIDDEN)) hidden = true;
    }
    bool maximized = vertical && horizontal;
    if (!w->visible || (maximized == w->maximized && hidden == w->minimized)) return;
    w->maximized = maximized;
    w->minimized = hidden;
    push_event((Event){.kind = EV_STATE});
}

static void manager_message(Window *w, const u8 *p) {
    enum { SUBSTRUCTURE_NOTIFY_AND_REDIRECT = 1 << 19 | 1 << 20, EVENT = 32 };
    u32 protocol = get32(p + 12);
    if (get32(p + 8) != atom(A_WM_PROTOCOLS)) return;
    if (protocol == atom(A_WM_DELETE_WINDOW)) push_event((Event){.kind = EV_CLOSE});
    if (protocol == atom(A_NET_WM_SYNC_REQUEST)) {
        w->sync_low = get32(p + 20);
        w->sync_high = get32(p + 24);
        w->sync_wanted = true;
    }
    if (protocol == atom(A_NET_WM_PING)) {                            // "are you alive?" goes back as it came
        u8 answer[EVENT];
        memcpy(answer, p, EVENT);
        memcpy(answer + 4, &desktop.x.root, 4);
        x11_send(&desktop.x, X_SEND_EVENT, 0, X11_WORDS(desktop.x.root, SUBSTRUCTURE_NOTIFY_AND_REDIRECT), answer, EVENT);
    }
}

static void exposed(Window *w, const u8 *p) {
    Rect r = {get16(p + 8), get16(p + 10), get16(p + 12), get16(p + 14)};
    if (w->drawn) picture_present(&w->picture, w->id, w->gc, w->depth, &r, 1);  // we still have the picture; the app need not know
}

static void size_changed(Window *w, int width, int height) {
    if (width == w->asked_width && height == w->asked_height) return confirm_size(w);
    w->asked_width = width;
    w->asked_height = height;
    push_event((Event){.kind = EV_RESIZE, .w = width, .h = height, .scale = w->scale});
}

static void focus_changed(Window *w, const u8 *p) {
    enum { NORMAL = 0, WHILE_GRABBED = 3, POINTER = 5 };
    bool in = (p[0] & 0x7F) == X_FOCUS_IN;
    if ((p[8] != NORMAL && p[8] != WHILE_GRABBED) || p[1] >= POINTER || in == w->focused) return;
    w->focused = in;
    x_input_forget_keys();
    push_event((Event){.kind = in ? EV_FOCUS : EV_BLUR});
}

void x_window_event(const u8 *p, size_t len) {
    Window *w = &the_window;
    int type = p[0] & 0x7F;
    if (!w->id) return;
    if (x_input_event(p, len)) return;
    if (get32(p + 4) != w->id) return;
    switch (type) {
    case X_EXPOSE: return exposed(w, p);
    case X_FOCUS_IN: case X_FOCUS_OUT: return focus_changed(w, p);
    case X_CLIENT_MESSAGE: return manager_message(w, p);
    case X_CONFIGURE_NOTIFY: return size_changed(w, get16(p + 20), get16(p + 22));
    case X_PROPERTY_NOTIFY:
        if (get32(p + 8) == atom(A_NET_WM_STATE)) read_state(w);
        return;
    default: return;
    }
}

void x_window_settings_changed(void) {
    enum { WIDTH_AND_HEIGHT = 12 };
    X11 *x = &desktop.x;
    Window *w = &the_window;
    if (!w->id) return;
    free_cursors(w);
    x_window_set_cursor(w, w->cursor);
    float before = w->scale, now = desktop.settings.scale;
    if (before == now) return;
    // From the size asked for last, since the app may not have taken it yet.
    int width = (int)((float)w->asked_width / before * now + 0.5f), height = (int)((float)w->asked_height / before * now + 0.5f);
    w->scale = now;
    set_size_hints();
    if (w->maximized) width = w->asked_width, height = w->asked_height;
    else x11_call(x, X_CONFIGURE_WINDOW, 0, w->id, WIDTH_AND_HEIGHT, (u32)width, (u32)height);
    w->asked_width = width;                                           // a window manager that refuses tells us the old size again
    w->asked_height = height;
    push_event((Event){.kind = EV_RESIZE, .w = width, .h = height, .scale = now});
}
