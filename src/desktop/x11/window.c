// The app's window. It has no frame from the window manager, which is asked for everything else:
// moving, resizing, maximising and bringing to the front all go through the messages of the
// "Extended Window Manager Hints" that freedesktop.org documents.
#include "x11.h"
#include "base/arena.h"
#include "base/error.h"
#include <string.h>

static int to_pixels(int points, float scale) {
    return (int)((float)points * scale + 0.5f);
}

static void push_state_event(void) {
    push_event((DesktopEvent){.kind = EV_STATE});
}

static void push_size_event(int width, int height, float scale) {
    push_event((DesktopEvent){.kind = EV_RESIZE,
                              .resize = {.width = width, .height = height, .scale = scale}});
}

// ---- opening and closing

// See confirm_size_drawn().
static void create_sync_counter(void) {
    enum { SYNC_INITIALIZE = 0, SYNC_CREATE_COUNTER = 2, VERSION_3_0 = 3 };
    u8 sync = x11.extensions.sync.major;
    if (!sync) return;
    x11.window.sync.counter = x_new_id();
    x_call(sync, SYNC_INITIALIZE, VERSION_3_0);
    x_call(sync, SYNC_CREATE_COUNTER, x11.window.sync.counter, 0, 0);
}

static void create_window(int width, int height) {
    const XScreen *screen = &x11.screen;
    X11Window *own = &x11.window;
    u32 visual = screen->rgb_visual ? screen->rgb_visual : screen->argb_visual;
    own->depth = screen->rgb_visual ? 24 : 32;
    own->asked_width = width;
    own->asked_height = height;
    own->colormap = x_create_colormap(screen->root, visual);
    own->id = x_create_window(screen->root,
                              &(XWindowAttributes){.depth = own->depth,
                                                   .visual = visual,
                                                   .colormap = own->colormap,
                                                   .x = MAX((screen->width - width) / 2, 0),
                                                   .y = MAX((screen->height - height) / 2, 0),
                                                   .width = width,
                                                   .height = height,
                                                   .event_mask = WANT_KEYS | WANT_BUTTONS
                                                                 | WANT_CROSSING | WANT_MOTION
                                                                 | WANT_EXPOSURE | WANT_STRUCTURE
                                                                 | WANT_FOCUS | WANT_PROPERTIES});
    own->gc = x_create_gc(own->id);
    create_sync_counter();
}

bool x11_window_open(Window *w, Err *err) {
    if (!x11.screen.rgb_visual && !x11.screen.argb_visual)
        return fail(err, "The X server has no 24-bit colour");
    w->scale = desktop.settings.scale;
    w->width = to_pixels(w->want_width, w->scale);
    w->height = to_pixels(w->want_height, w->scale);
    create_window(w->width, w->height);
    x11_set_hints();
    x11_forget_keys();
    x11_xinput2_start();
    push_size_event(w->width, w->height, w->scale);
    return true;
}

void x11_window_close(void) {
    enum { SYNC_DESTROY_COUNTER = 6 };
    X11Window *own = &x11.window;
    x11_picture_free();
    x11_cursors_free();
    if (own->sync.counter)
        x_call(x11.extensions.sync.major, SYNC_DESTROY_COUNTER, own->sync.counter);
    x_free_gc(own->gc);
    x_destroy_window(own->id);
    x_free_colormap(own->colormap);
    x_flush();
    *own = (X11Window){0};
}

u32 x11_window_id(void) {
    return x11.window.id;
}

// ---- showing and hiding

void x11_ask_manager(X11AtomIndex message, const u32 data[5]) {
    XClientMessageEvent e = {.type = X_CLIENT_MESSAGE,
                             .format = 32,
                             .window = x11.window.id,
                             .message_type = atom(message)};
    memcpy(e.data.l, data, sizeof e.data.l);
    x_send_event(x11.screen.root, WANT_SUBSTRUCTURE, &e);
}

static void appear(Window *w) {
    const char *startup_id = desktop.startup_id;
    const u32 maximized[] = {atom(A_NET_WM_STATE_MAXIMIZED_VERT),
                             atom(A_NET_WM_STATE_MAXIMIZED_HORZ)};
    // The window manager forgot it when the window was hidden.
    if (w->maximized)
        x_change_property_words(x11.window.id, atom(A_NET_WM_STATE), ATOM_ATOM, maximized,
                                COUNT(maximized));
    if (*startup_id)
        x_change_property_text(x11.window.id, atom(A_NET_STARTUP_ID), atom(A_UTF8_STRING),
                               startup_id, strlen(startup_id));
    x_map_window(x11.window.id);
    w->visible = true;
    push_state_event();
    x11_finish_startup();
}

void x11_window_show(Window *w) {
    // The person asked for it, so that it isn't held back as a window that pushes itself forward.
    enum { SOURCE_PAGER = 2 };
    if (!w->visible)
        appear(w);
    else
        x_map_window(x11.window.id); // brings it back when it is minimised
    x11_ask_manager(A_NET_ACTIVE_WINDOW, (const u32[5]){SOURCE_PAGER, x11.time});
    x_flush();
}

// So that it comes back in the same place, whatever the window manager would choose.
static void remember_place(const Window *w) {
    X11Window *own = &x11.window;
    if (w->maximized || w->minimized) return;
    if (!x_translate_origin(own->id, x11.screen.root, &own->x, &own->y)) return;
    own->placed = true;
    x11_set_size_hints();
    x_move_window(own->id, own->x, own->y);
}

void x11_window_hide(Window *w) {
    if (!w->visible) return;
    w->visible = w->focused = w->minimized = false;
    x_unmap_window(x11.window.id);
    // A minimised window is unmapped already, so the manager is told as well.
    XUnmapEvent e = {.type = X_UNMAP_NOTIFY, .event = x11.screen.root, .window = x11.window.id};
    x_send_event(x11.screen.root, WANT_SUBSTRUCTURE, &e);
    remember_place(w);
    x_flush();
    push_state_event();
}

void x11_window_minimize(void) {
    enum { ICONIC_STATE = 3 };
    x11_ask_manager(A_WM_CHANGE_STATE, (const u32[5]){ICONIC_STATE});
    x_flush();
}

// ---- maximising, moving and resizing

enum { SOURCE_APPLICATION = 1 };

void x11_window_toggle_maximize(void) {
    enum { NET_WM_STATE_TOGGLE = 2 };
    x11_ask_manager(A_NET_WM_STATE,
                    (const u32[5]){NET_WM_STATE_TOGGLE, atom(A_NET_WM_STATE_MAXIMIZED_VERT),
                                   atom(A_NET_WM_STATE_MAXIMIZED_HORZ), SOURCE_APPLICATION});
    x_flush();
}

// The directions of a drag as _NET_WM_MOVERESIZE counts them.
enum { DRAG_MOVE = 8 };
static const u8 RESIZE_DIRECTIONS[] = {
    [EDGE_TOP_LEFT] = 0,     [EDGE_TOP] = 1,    [EDGE_TOP_RIGHT] = 2,   [EDGE_RIGHT] = 3,
    [EDGE_BOTTOM_RIGHT] = 4, [EDGE_BOTTOM] = 5, [EDGE_BOTTOM_LEFT] = 6, [EDGE_LEFT] = 7,
};

// The window manager can only take over the drag after we let go of the mouse. It also keeps the
// release of the button to itself, so the app hears of one from us.
static void hand_over_drag(u32 direction) {
    X11Press p = x11.pointer.last_press;
    x_ungrab_pointer();
    x11_ask_manager(A_NET_WM_MOVERESIZE, (const u32[5]){(u32)p.root_x, (u32)p.root_y, direction,
                                                        (u32)p.button, SOURCE_APPLICATION});
    x_flush();
    push_event(
        (DesktopEvent){.kind = EV_MOUSE_UP, .mouse = {.x = p.x, .y = p.y, .button = p.button}});
}

void x11_window_start_move(void) {
    hand_over_drag(DRAG_MOVE);
}

void x11_window_start_resize(Edge edge) {
    if (edge != EDGE_NONE) hand_over_drag(RESIZE_DIRECTIONS[edge]);
}

// ---- how it looks

void x11_window_set_cursor(Cursor c) {
    x11_cursor_show(c);
    x_flush();
}

void x11_window_set_icon(const u32 *argb, int width, int height) {
    size_t pixels = (size_t)width * (size_t)height;
    if (pixels * 4 + X_IMAGE_OVERHEAD > x11.connection.max_request) return;
    Arena a = {0};
    u32 *icon = NEW_ARRAY(&a, u32, 2 + pixels);
    icon[0] = (u32)width;
    icon[1] = (u32)height;
    memcpy(icon + 2, argb, pixels * 4);
    x_change_property_words(x11.window.id, atom(A_NET_WM_ICON), ATOM_CARDINAL, icon, 2 + pixels);
    arena_release(&a);
}

void x11_window_apply_size(Window *w, int width, int height) {
    if (!x11.window.id) return;
    w->width = width;
    w->height = height;
    if (width != x11.picture.width || height != x11.picture.height)
        x11_picture_resize(width, height);
}

u32 *x11_window_pixels(Window *w, int *stride) {
    if (!x11.picture.pixels) x11_window_apply_size(w, w->width, w->height);
    x_wait_done(x11.picture.last_present);
    *stride = x11.picture.stride;
    return x11.picture.pixels;
}

// The window manager waits for this before it shows the next size, so that its frame and our
// picture grow together.
static void confirm_size_drawn(void) {
    enum { SYNC_SET_COUNTER = 3 };
    typeof(x11.window.sync) *sync = &x11.window.sync;
    if (sync->wanted)
        x_call(x11.extensions.sync.major, SYNC_SET_COUNTER, sync->counter, sync->high, sync->low);
    sync->wanted = false;
}

void x11_window_present(const Rect *changed, size_t count) {
    if (!x11.picture.pixels) return;
    x11.picture.drawn = true;
    confirm_size_drawn();
    x11_picture_present(changed, count);
}

// ---- events

static void read_state(Window *w) {
    XProperty p = x_get_property(x11.window.id, atom(A_NET_WM_STATE), false);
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
    push_state_event();
}

// "Are you alive?" goes back as it came.
static void answer_ping(const XClientMessageEvent *e) {
    XClientMessageEvent pong = *e;
    pong.window = x11.screen.root;
    x_send_event(x11.screen.root, WANT_SUBSTRUCTURE, &pong);
}

static void manager_message(const XClientMessageEvent *e) {
    if (e->message_type != atom(A_WM_PROTOCOLS)) return;
    u32 protocol = e->data.l[0];
    if (protocol == atom(A_WM_DELETE_WINDOW)) push_event((DesktopEvent){.kind = EV_CLOSE});
    if (protocol == atom(A_NET_WM_PING)) answer_ping(e);
    if (protocol == atom(A_NET_WM_SYNC_REQUEST)) {
        // To be done once the size that comes next has been drawn.
        x11.window.sync.low = e->data.l[2];
        x11.window.sync.high = e->data.l[3];
        x11.window.sync.wanted = true;
    }
}

// We still have the picture, so the app need not know.
static void exposed(const XExposeEvent *e) {
    if (!x11.picture.drawn) return;
    x11_picture_present(&(Rect){e->x, e->y, e->width, e->height}, 1);
}

static void size_changed(const Window *w, int width, int height) {
    X11Window *own = &x11.window;
    if (width == own->asked_width && height == own->asked_height) {
        confirm_size_drawn();
        return;
    }
    own->asked_width = width;
    own->asked_height = height;
    push_size_event(width, height, w->scale);
}

static void focus_changed(Window *w, const XFocusEvent *e) {
    enum { MODE_NORMAL = 0, MODE_WHILE_GRABBED = 3, DETAIL_POINTER = 5 };
    bool in = x_event_type((const XEvent *)e) == X_FOCUS_IN;
    // Grabs come and go without the focus going anywhere, and from DETAIL_POINTER on it is about
    // the window under the pointer.
    if (e->mode != MODE_NORMAL && e->mode != MODE_WHILE_GRABBED) return;
    if (e->detail >= DETAIL_POINTER || in == w->focused) return;
    w->focused = in;
    x11_forget_keys();
    push_event((DesktopEvent){.kind = in ? EV_FOCUS : EV_BLUR});
}

void x11_window_event(const XEvent *e) {
    Window *w = &desktop.window;
    u32 id = x11.window.id;
    if (!id) return;
    switch (x_event_type(e)) {
    case X_EXPOSE:
        if (e->expose.window == id) exposed(&e->expose);
        break;
    case X_FOCUS_IN:
    case X_FOCUS_OUT:
        if (e->focus.event == id) focus_changed(w, &e->focus);
        break;
    case X_CLIENT_MESSAGE:
        if (e->client_message.window == id) manager_message(&e->client_message);
        break;
    case X_CONFIGURE_NOTIFY:
        if (e->configure.event == id) size_changed(w, e->configure.width, e->configure.height);
        break;
    case X_PROPERTY_NOTIFY:
        if (e->property.window == id && e->property.atom == atom(A_NET_WM_STATE)) read_state(w);
        break;
    default: break;
    }
}

// The person chose another scale or other cursors.
void x11_window_settings_changed(void) {
    Window *w = &desktop.window;
    X11Window *own = &x11.window;
    if (!own->id) return;
    x11_cursors_free();
    x11_window_set_cursor(w->cursor);

    float before = w->scale, after = desktop.settings.scale;
    if (before == after) return;
    w->scale = after;
    x11_set_size_hints();
    if (!w->maximized) {
        // From the size asked for last; the app may not have taken it yet.
        own->asked_width = (int)((float)own->asked_width / before * after + 0.5f);
        own->asked_height = (int)((float)own->asked_height / before * after + 0.5f);
        // A window manager that refuses tells us the old size again.
        x_resize_window(own->id, own->asked_width, own->asked_height);
    }
    push_size_event(own->asked_width, own->asked_height, after);
}
