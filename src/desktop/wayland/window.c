// The window: its surface with everything that hangs on it, the size that the compositor gives it
// and the scale. A Wayland window can't be hidden and kept, so its surface only exists while it is
// shown.
#include "wayland.h"
#include "base/error.h"

static int pixels_of(int points) {
    return MAX((int)((float)points * wayland.window.scale + 0.5f), 1);
}

static void push_state_event(void) {
    push_event((DesktopEvent){.kind = EV_STATE});
}

static void push_resize_event(void) {
    const WaylandWindow *win = &wayland.window;
    push_event((DesktopEvent){.kind = EV_RESIZE,
                              .resize = {.width = pixels_of(win->width),
                                         .height = pixels_of(win->height),
                                         .scale = win->scale}});
}

// ---- scale

// The largest of the outputs that the window is on. While it isn't on any yet, the first one is as
// good a guess as any.
static int scale_of_outputs(void) {
    int largest = 0;
    for (size_t i = 0; i < wayland.output_count; i++)
        if (wayland.outputs[i].shows_window) largest = MAX(largest, wayland.outputs[i].scale);
    if (!largest && wayland.output_count) largest = wayland.outputs[0].scale;
    return MAX(largest, 1);
}

// The most exact thing that the compositor told us.
static float current_scale(void) {
    const WaylandWindow *win = &wayland.window;
    if (win->scale_in_120ths && win->viewport) return (float)win->scale_in_120ths / 120;
    if (win->whole_scale) return (float)win->whole_scale;
    return (float)scale_of_outputs();
}

static void update_scale(void) {
    WaylandWindow *win = &wayland.window;
    // Hidden: the picture stays as it is, and showing the window brings the real scale.
    if (desktop.window.open && !win->surface) return;
    float scale = current_scale();
    if (scale == win->scale) return;
    win->scale = scale;
    if (!win->surface) return;
    push_resize_event();
    wayland_show_cursor();
}

void wayland_outputs_changed(void) {
    update_scale();
}

// ---- the surface

static void create_extensions(void) {
    WaylandWindow *win = &wayland.window;
    const Globals *g = &wayland.globals;
    if (g->decoration_manager) {
        win->decoration = zxdg_decoration_manager_get_toplevel_decoration(g->decoration_manager,
                                                                          win->toplevel);
        zxdg_toplevel_decoration_set_mode(win->decoration, ZXDG_DECORATION_MODE_CLIENT_SIDE);
    }
    if (g->viewporter) win->viewport = wp_viewporter_get_viewport(g->viewporter, win->surface);
    // Of no use without a viewport, which scales the picture to the window.
    if (g->viewporter && g->fractional_scale_manager)
        win->fractional_scale = wp_fractional_scale_manager_get_fractional_scale(
            g->fractional_scale_manager, win->surface);
}

static void create_surface(const Window *w) {
    WaylandWindow *win = &wayland.window;
    win->surface = wl_compositor_create_surface(wayland.globals.compositor);
    win->xdg_surface = xdg_wm_base_get_xdg_surface(wayland.globals.wm_base, win->surface);
    win->toplevel = xdg_surface_get_toplevel(win->xdg_surface);
    xdg_toplevel_set_title(win->toplevel, w->title);
    xdg_toplevel_set_app_id(win->toplevel, desktop.app_id);
    xdg_toplevel_set_min_size(win->toplevel, w->min_width, w->min_height);
    create_extensions();
    if (w->maximized) xdg_toplevel_set_maximized(win->toplevel);
    // Without a picture: this asks for the first configuration.
    wl_surface_commit(win->surface);
}

static void destroy(u32 *object, void (*send_destroy)(u32 object)) {
    if (*object) send_destroy(*object);
    forget_object(*object);
    *object = 0;
}

static void destroy_surface(void) {
    WaylandWindow *win = &wayland.window;
    destroy(&win->fractional_scale, wp_fractional_scale_destroy);
    destroy(&win->viewport, wp_viewport_destroy);
    destroy(&win->decoration, zxdg_toplevel_decoration_destroy);
    destroy(&win->toplevel, xdg_toplevel_destroy);
    destroy(&win->xdg_surface, xdg_surface_destroy);
    destroy(&win->surface, wl_surface_destroy);
    win->configured = 0;
    win->scale_in_120ths = win->whole_scale = 0;
    wayland_picture_surface_gone();
    for (size_t i = 0; i < wayland.output_count; i++)
        wayland.outputs[i].shows_window = false;
    // Nobody tells us that the pointer and the keyboard left a surface that is gone, and a held key
    // would repeat for ever.
    wayland_keyboard_focus(false);
    wayland.pointer.inside = false;
}

static bool wait_for_configuration(void) {
    enum { TRIES = 10 };
    for (int i = 0; i < TRIES && !wayland.window.configured; i++)
        if (!wayland_round_trip()) return false;
    return wayland.window.configured;
}

// ---- open and close

bool wayland_window_open(Window *w, bool shown, Err *err) {
    WaylandWindow *win = &wayland.window;
    win->scale = 0;
    update_scale();
    win->width = win->normal_width = w->want_width;
    win->height = win->normal_height = w->want_height;
    if (shown) {
        create_surface(w);
        if (!wait_for_configuration()) {
            wayland_window_close();
            return fail(err, "The Wayland compositor does not show the window");
        }
        w->visible = true;
        push_state_event();
    }
    push_resize_event();
    w->scale = win->scale;
    w->width = pixels_of(win->width);
    w->height = pixels_of(win->height);
    return true;
}

void wayland_window_close(void) {
    destroy_surface();
    wayland_flush();
    wayland_picture_free();
    wayland.window = (WaylandWindow){0};
}

// Only whoever was clicked on can give us the right to.
static void bring_to_front(void) {
    if (!desktop.activation_token[0] || !wayland.globals.activation) return;
    xdg_activation_activate(wayland.globals.activation, desktop.activation_token,
                            wayland.window.surface);
    desktop.activation_token[0] = 0;
}

void wayland_window_show(Window *w) {
    if (!w->visible) {
        create_surface(w);
        wayland_picture_show_all();
        w->visible = true;
        push_state_event();
    }
    bring_to_front();
    wayland_flush();
}

void wayland_window_hide(Window *w) {
    if (!w->visible) return;
    destroy_surface();
    wayland_flush();
    w->visible = w->focused = w->minimized = false;
    push_state_event();
}

void wayland_window_minimize(void) {
    if (wayland.window.toplevel) xdg_toplevel_set_minimized(wayland.window.toplevel);
    wayland_flush();
}

void wayland_window_toggle_maximize(const Window *w) {
    u32 toplevel = wayland.window.toplevel;
    if (!toplevel) return;
    if (w->maximized)
        xdg_toplevel_unset_maximized(toplevel);
    else
        xdg_toplevel_set_maximized(toplevel);
    wayland_flush();
}

// ---- drags that the compositor carries out

// It keeps the button's release to itself.
static void drag_begun(void) {
    const Pointer *p = &wayland.pointer;
    wayland_flush();
    push_event((DesktopEvent){.kind = EV_MOUSE_UP,
                              .mouse = {.x = p->x, .y = p->y, .button = p->pressed_button}});
}

void wayland_window_start_move(void) {
    if (!wayland.window.toplevel) return;
    xdg_toplevel_move(wayland.window.toplevel, wayland.globals.seat, wayland.pointer.press_serial);
    drag_begun();
}

void wayland_window_start_resize(Edge edge) {
    enum {
        TOP = XDG_TOPLEVEL_RESIZE_EDGE_TOP,
        BOTTOM = XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM,
        LEFT = XDG_TOPLEVEL_RESIZE_EDGE_LEFT,
        RIGHT = XDG_TOPLEVEL_RESIZE_EDGE_RIGHT,
    };
    static const u8 EDGES[] = {
        [EDGE_TOP] = TOP,
        [EDGE_BOTTOM] = BOTTOM,
        [EDGE_LEFT] = LEFT,
        [EDGE_RIGHT] = RIGHT,
        [EDGE_TOP_LEFT] = TOP | LEFT,
        [EDGE_TOP_RIGHT] = TOP | RIGHT,
        [EDGE_BOTTOM_LEFT] = BOTTOM | LEFT,
        [EDGE_BOTTOM_RIGHT] = BOTTOM | RIGHT,
    };
    if (!wayland.window.toplevel || edge == EDGE_NONE) return;
    xdg_toplevel_resize(wayland.window.toplevel, wayland.globals.seat, wayland.pointer.press_serial,
                        EDGES[edge]);
    drag_begun();
}

// ---- events
// A configuration, which is a size and a state, comes as an event to the toplevel; the
// xdg_surface's event then says that this was all.

static void toplevel_configure(Event *e) {
    enum { LARGEST = 16384, STATE_MAXIMIZED = 1, STATE_SUSPENDED = 9 };
    typeof(wayland.window.announced) *next = &wayland.window.announced;
    int width = event_int(e), height = event_int(e);
    next->width = MIN(width, LARGEST);
    next->height = MIN(height, LARGEST);
    next->maximized = next->suspended = false;
    Bytes states = event_array(e);
    for (size_t i = 0; i + sizeof(u32) <= states.len; i += sizeof(u32)) {
        u32 state = get32(states.ptr + i);
        if (state == STATE_MAXIMIZED) next->maximized = true;
        // Minimised, or fully covered.
        if (state == STATE_SUSPENDED) next->suspended = true;
    }
}

static void toplevel_event(Event *e) {
    if (e->opcode == XDG_TOPLEVEL_CONFIGURE) toplevel_configure(e);
    if (e->opcode == XDG_TOPLEVEL_CLOSE) push_event((DesktopEvent){.kind = EV_CLOSE});
}

static void take_state(bool maximized, bool minimized) {
    Window *w = &desktop.window;
    bool changed = maximized != w->maximized || minimized != w->minimized;
    w->maximized = maximized;
    w->minimized = minimized;
    if (changed && w->open) push_state_event();
}

// The compositor leaves a size out, as 0, where the choice is ours.
static bool take_size(void) {
    WaylandWindow *win = &wayland.window;
    int width = win->announced.width > 0 ? win->announced.width : win->normal_width;
    int height = win->announced.height > 0 ? win->announced.height : win->normal_height;
    if (!win->announced.maximized) {
        win->normal_width = width;
        win->normal_height = height;
    }
    bool changed = width != win->width || height != win->height;
    win->width = width;
    win->height = height;
    return changed;
}

static void configured(u32 serial) {
    WaylandWindow *win = &wayland.window;
    bool first = !win->configured;
    win->configured = serial;
    take_state(win->announced.maximized, win->announced.suspended);
    if (take_size())
        push_resize_event();
    else
        wayland_picture_same_size(first);
}

static void surface_event(Event *e) {
    enum { LARGEST_SCALE = 10 };
    // The cursor has a surface too.
    if (e->object != wayland.window.surface) return;
    if (e->opcode == WL_SURFACE_PREFERRED_BUFFER_SCALE) {
        int scale = event_int(e);
        wayland.window.whole_scale = CLAMP(scale, 1, LARGEST_SCALE);
    } else if (e->opcode == WL_SURFACE_ENTER || e->opcode == WL_SURFACE_LEAVE) {
        u32 object = event_uint(e);
        for (size_t i = 0; i < wayland.output_count; i++)
            if (wayland.outputs[i].object == object)
                wayland.outputs[i].shows_window = e->opcode == WL_SURFACE_ENTER;
    }
    update_scale();
}

static void preferred_scale(Event *e) {
    enum { SMALLEST = 60, LARGEST = 1200 };
    int scale = event_int(e);
    wayland.window.scale_in_120ths = CLAMP(scale, SMALLEST, LARGEST);
    update_scale();
}

void wayland_window_event(Event *e) {
    switch (e->interface) {
    case XDG_TOPLEVEL: toplevel_event(e); break;
    case XDG_SURFACE: configured(event_uint(e)); break;
    case WL_SURFACE: surface_event(e); break;
    case WP_FRACTIONAL_SCALE: preferred_scale(e); break;
    default: break;
    }
}
