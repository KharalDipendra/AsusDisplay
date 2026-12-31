// The window under Wayland. The compositor says how large it may be and when it wants the next picture; the app draws into memory of
// its own, and what changed is copied into a buffer that the compositor is not reading at the moment.
#include "wayland.h"
#include <stdlib.h>

typedef struct { WlMemory memory; bool busy; Rect stale; } Buffer;    // stale: drawn since this buffer was last shown

static struct {
    u32 surface, xdg_surface, toplevel, decoration, viewport, scale_object, frame;
    // Sizes are in the compositor's units, points.
    int width, height;                                                // asked for last
    int normal_width, normal_height;                                  // when not maximised
    int next_width, next_height;                                      // of the configuration that is being announced
    bool next_maximized, next_suspended;
    int drawn_width, drawn_height;                                    // what the picture is for
    u32 configured, to_confirm, confirmed;                            // numbers of the last configuration, of the picture's, and of the last we answered
    int fraction, whole;                                              // the scale: in 120ths, or as a whole number; 0 when not said
    float scale;
    u32 *pixels;                                                      // the app draws here
    int pixel_width, pixel_height;
    bool awaits_picture;                                              // the app was told a new size and has not drawn it yet
    Rect changed;                                                     // since the last picture that was shown
    Buffer buffers[4];
} win;

u32 wl_window_surface(void) { return win.surface; }
float wl_scale(void) { return win.scale; }
static int pixels_of(int points) { return MAX((int)((float)points * win.scale + 0.5f), 1); }

// ---------------------------------------------------------------- buffers

static Rect both(Rect a, Rect b) {
    if (!a.w || !a.h) return b;
    if (!b.w || !b.h) return a;
    int x = MIN(a.x, b.x), y = MIN(a.y, b.y);
    return (Rect){x, y, MAX(a.x + a.w, b.x + b.w) - x, MAX(a.y + a.h, b.y + b.h) - y};
}
static Rect inside(Rect r) {
    int left = CLAMP(r.x, 0, win.pixel_width), top = CLAMP(r.y, 0, win.pixel_height);
    return (Rect){left, top, CLAMP(r.x + r.w, left, win.pixel_width) - left, CLAMP(r.y + r.h, top, win.pixel_height) - top};
}

static Buffer *free_buffer(void) {
    for (size_t i = 0; i < COUNT(win.buffers); i++) {
        Buffer *b = &win.buffers[i];
        bool fits = b->memory.id && b->memory.width == win.pixel_width && b->memory.height == win.pixel_height;
        if (b->busy) continue;
        if (fits) return b;
        wl_memory_free(&b->memory);
        *b = (Buffer){.stale = {0, 0, win.pixel_width, win.pixel_height}};
        return wl_memory_make(&b->memory, win.pixel_width, win.pixel_height, false) ? b : NULL;
    }
    return NULL;
}

static void copy_picture(Buffer *b, Rect r) {
    for (int y = r.y; y < r.y + r.h; y++) {
        size_t at = (size_t)y * (size_t)win.pixel_width + (size_t)r.x;
        memcpy(b->memory.pixels + at, win.pixels + at, (size_t)r.w * 4);
    }
}

static void confirm_size(void) {
    if (!win.to_confirm) return;
    if (win.to_confirm != win.confirmed) wl_call(win.xdg_surface, XDG_SURFACE_ACK_CONFIGURE, win.to_confirm);
    win.confirmed = win.to_confirm;                                   // a new scale alone brings no new number, and twice is an error
    wl_call(win.xdg_surface, XDG_SURFACE_SET_GEOMETRY, 0, 0, (u32)win.drawn_width, (u32)win.drawn_height);
    if (win.viewport) wl_call(win.viewport, VIEWPORT_SET_DESTINATION, (u32)win.drawn_width, (u32)win.drawn_height);
    else wl_call(win.surface, SURFACE_SET_BUFFER_SCALE, (u32)the_window.scale);  // the picture's, which may lag behind win.scale
    win.to_confirm = 0;
}

// Shows what changed, unless the compositor has not taken the last picture yet or all buffers are in use: then its answer gets us here again.
static void show_changes(void) {
    if (!win.toplevel || !win.configured || win.frame || !win.changed.w || !win.changed.h) return;
    Buffer *b = free_buffer();
    if (!b) return;
    copy_picture(b, both(b->stale, win.changed));
    for (size_t i = 0; i < COUNT(win.buffers); i++) win.buffers[i].stale = both(win.buffers[i].stale, win.changed);
    b->stale = (Rect){0};
    b->busy = true;
    confirm_size();
    win.frame = wl_new(WL_FRAME);
    wl_call(win.surface, SURFACE_ATTACH, b->memory.id, 0, 0);
    wl_call(win.surface, SURFACE_DAMAGE_BUFFER, (u32)win.changed.x, (u32)win.changed.y, (u32)win.changed.w, (u32)win.changed.h);
    wl_call(win.surface, SURFACE_FRAME, win.frame);
    wl_call(win.surface, SURFACE_COMMIT);
    wl_flush();
    win.changed = (Rect){0};
    win.awaits_picture = false;
}

u32 *wl_window_pixels(int *stride) {
    if (!win.pixels) wl_window_apply_size(the_window.width, the_window.height);
    *stride = win.pixel_width;
    return win.pixels;
}

void wl_window_present(const Rect *changed, size_t count) {
    if (!count) win.changed = (Rect){0, 0, win.pixel_width, win.pixel_height};
    for (size_t i = 0; i < count; i++) win.changed = both(win.changed, inside(changed[i]));
    show_changes();
}

// ---------------------------------------------------------------- size and scale

void wl_window_apply_size(int width, int height) {
    the_window.width = width;
    the_window.height = height;
    the_window.scale = win.scale;
    win.drawn_width = win.width;
    win.drawn_height = win.height;
    win.to_confirm = win.configured;
    if (win.pixels && width == win.pixel_width && height == win.pixel_height) return;
    free(win.pixels);
    win.pixels = calloc((size_t)width * (size_t)height, sizeof *win.pixels);
    if (!win.pixels) abort();
    win.pixel_width = width;
    win.pixel_height = height;
    for (size_t i = 0; i < COUNT(win.buffers); i++) win.buffers[i].stale = (Rect){0, 0, width, height};
    win.changed = (Rect){0};
    win.awaits_picture = true;
    win.frame = 0;                                                    // the new size is shown at once
}

static void announce_size(void) {
    push_event((Event){.kind = EV_RESIZE, .w = pixels_of(win.width), .h = pixels_of(win.height), .scale = win.scale});
}

static void find_scale(void) {
    if (the_window.open && !win.surface) return;                      // hidden: the picture stays as it is, showing brings the real scale
    int whole = win.whole;
    for (size_t i = 0; i < wl.output_count && !win.whole; i++) if (wl.outputs[i].shows_window) whole = MAX(whole, wl.outputs[i].scale);
    for (size_t i = 0; i < wl.output_count && !whole; i++) whole = wl.outputs[i].scale;  // not on any yet: a guess
    float scale = win.fraction && win.viewport ? (float)win.fraction / 120 : (float)MAX(whole, 1);
    if (scale == win.scale) return;
    win.scale = scale;
    if (!win.surface) return;
    announce_size();
    wl_show_cursor();
}
void wl_outputs_changed(void) { find_scale(); }

static void set_min_size(const Window *w) { wl_call(win.toplevel, TOPLEVEL_SET_MIN_SIZE, (u32)w->min_width, (u32)w->min_height); }

// ---------------------------------------------------------------- the surface

static void text_request(u32 object, u32 request, const char *text) {
    wl_begin(object, request);
    wl_put_text(text);
    wl_end();
}

static void create_surface(const Window *w) {
    enum { DRAWN_BY_US = 1 };
    win.surface = wl_new(WL_SURFACE);
    win.xdg_surface = wl_new(WL_XDG_SURFACE);
    win.toplevel = wl_new(WL_TOPLEVEL);
    wl_call(wl.compositor, COMPOSITOR_CREATE_SURFACE, win.surface);
    wl_call(wl.wm_base, WM_BASE_GET_XDG_SURFACE, win.xdg_surface, win.surface);
    wl_call(win.xdg_surface, XDG_SURFACE_GET_TOPLEVEL, win.toplevel);
    text_request(win.toplevel, TOPLEVEL_SET_TITLE, w->title);
    text_request(win.toplevel, TOPLEVEL_SET_APP_ID, desktop.app_id);
    set_min_size(w);
    if (wl.decorations) {
        win.decoration = wl_new(WL_DECORATION);
        wl_call(wl.decorations, DECORATION_MANAGER_GET, win.decoration, win.toplevel);
        wl_call(win.decoration, DECORATION_SET_MODE, DRAWN_BY_US);
    }
    if (wl.viewporter) {
        win.viewport = wl_new(WL_VIEWPORT);
        wl_call(wl.viewporter, VIEWPORTER_GET_VIEWPORT, win.viewport, win.surface);
    }
    if (wl.viewporter && wl.scales) {
        win.scale_object = wl_new(WL_FRACTIONAL_SCALE);
        wl_call(wl.scales, SCALE_MANAGER_GET, win.scale_object, win.surface);
    }
    if (w->maximized) wl_call(win.toplevel, TOPLEVEL_SET_MAXIMIZED);
    wl_call(win.surface, SURFACE_COMMIT);                             // without a picture: this asks for the first configuration
}

static void destroy(u32 *object, u32 request) {
    if (*object) wl_call(*object, request);
    wl_forget(*object);
    *object = 0;
}
static void destroy_surface(void) {
    destroy(&win.scale_object, FRACTIONAL_SCALE_DESTROY);
    destroy(&win.viewport, VIEWPORT_DESTROY);
    destroy(&win.decoration, DECORATION_DESTROY);
    destroy(&win.toplevel, TOPLEVEL_DESTROY);
    destroy(&win.xdg_surface, XDG_SURFACE_DESTROY);
    destroy(&win.surface, SURFACE_DESTROY);
    for (size_t i = 0; i < COUNT(win.buffers); i++) {
        wl_memory_free(&win.buffers[i].memory);
        win.buffers[i] = (Buffer){0};
    }
    for (size_t i = 0; i < wl.output_count; i++) wl.outputs[i].shows_window = false;
    wl_input_left_window();
    win.configured = win.to_confirm = win.confirmed = win.frame = 0;
    win.fraction = win.whole = 0;
}

static bool wait_for_configuration(void) {
    for (int i = 0; i < 10 && !win.configured; i++) if (!wl_round_trip()) return false;
    return win.configured != 0;
}

bool wl_window_open(Window *w, bool shown, Err *err) {
    win.scale = 0;
    find_scale();
    win.width = win.normal_width = w->want_width;
    win.height = win.normal_height = w->want_height;
    if (shown) {
        create_surface(w);
        if (!wait_for_configuration()) {
            wl_window_close();
            return fail(err, "The Wayland compositor does not show the window");
        }
        w->visible = true;
        push_event((Event){.kind = EV_STATE});
    }
    announce_size();
    w->scale = win.scale;
    w->width = pixels_of(win.width);
    w->height = pixels_of(win.height);
    return true;
}

void wl_window_close(void) {
    destroy_surface();
    wl_flush();
    free(win.pixels);
    memset(&win, 0, sizeof win);
}

// ---------------------------------------------------------------- what the app asks

static void bring_to_front(void) {
    if (!desktop.activation_token[0] || !wl.activation) return;       // only whoever was clicked on can give us the right to
    wl_begin(wl.activation, ACTIVATION_ACTIVATE);
    wl_put_text(desktop.activation_token);
    wl_put(win.surface);
    wl_end();
    desktop.activation_token[0] = 0;
}

void wl_window_show(Window *w) {
    if (!w->visible) {
        create_surface(w);
        w->visible = true;
        push_event((Event){.kind = EV_STATE});
        win.changed = (Rect){0, 0, win.pixel_width, win.pixel_height};  // shown as soon as the configuration comes
    }
    bring_to_front();
    wl_flush();
}

// A Wayland window cannot be hidden and kept, so its surface goes.
void wl_window_hide(Window *w) {
    if (!w->visible) return;
    destroy_surface();
    wl_flush();
    w->visible = w->focused = w->minimized = false;
    push_event((Event){.kind = EV_STATE});
}

void wl_window_minimize(void) {
    if (win.toplevel) wl_call(win.toplevel, TOPLEVEL_SET_MINIMIZED);
    wl_flush();
}
void wl_window_toggle_maximize(const Window *w) {
    if (win.toplevel) wl_call(win.toplevel, w->maximized ? TOPLEVEL_UNSET_MAXIMIZED : TOPLEVEL_SET_MAXIMIZED);
    wl_flush();
}

static void drag_begun(void) {
    wl_flush();
    push_event((Event){.kind = EV_MOUSE_UP, .button = wl_serials().button_pressed, .x = wl_serials().x, .y = wl_serials().y});
}
void wl_window_start_move(void) {
    if (!win.toplevel) return;
    wl_call(win.toplevel, TOPLEVEL_MOVE, wl.seat, wl_serials().button);
    drag_begun();
}
void wl_window_start_resize(Edge edge) {
    enum { TOP = 1, BOTTOM = 2, LEFT = 4, RIGHT = 8 };
    static const u8 edges[] = {[EDGE_TOP] = TOP, [EDGE_BOTTOM] = BOTTOM, [EDGE_LEFT] = LEFT, [EDGE_RIGHT] = RIGHT, [EDGE_TOP_LEFT] = TOP | LEFT,
                               [EDGE_TOP_RIGHT] = TOP | RIGHT, [EDGE_BOTTOM_LEFT] = BOTTOM | LEFT, [EDGE_BOTTOM_RIGHT] = BOTTOM | RIGHT};
    if (!win.toplevel || edge == EDGE_NONE) return;
    wl_call(win.toplevel, TOPLEVEL_RESIZE, wl.seat, wl_serials().button, edges[edge]);
    drag_begun();
}

// ---------------------------------------------------------------- events

// The toplevel announces a size and a state; the xdg_surface's event then says that this was all.
static void toplevel_event(WlEvent *e) {
    enum { CONFIGURE = 0, CLOSE = 1, MAXIMIZED = 1, SUSPENDED = 9 };
    if (e->code == CLOSE) push_event((Event){.kind = EV_CLOSE});
    if (e->code != CONFIGURE) return;
    enum { LARGEST = 16384 };
    int width = wl_i32(e), height = wl_i32(e);
    win.next_width = MIN(width, LARGEST);
    win.next_height = MIN(height, LARGEST);
    win.next_maximized = win.next_suspended = false;
    Bytes states = wl_array(e);
    for (size_t i = 0; i + 4 <= states.len; i += 4) {
        u32 state;
        memcpy(&state, states.ptr + i, 4);
        if (state == MAXIMIZED) win.next_maximized = true;
        if (state == SUSPENDED) win.next_suspended = true;            // minimised or fully covered
    }
}

static void configured(u32 serial) {
    Window *w = &the_window;
    int width = win.next_width > 0 ? win.next_width : win.normal_width, height = win.next_height > 0 ? win.next_height : win.normal_height;
    if (!win.next_maximized) {
        win.normal_width = width;
        win.normal_height = height;
    }
    bool state_changed = win.next_maximized != w->maximized || win.next_suspended != w->minimized;
    w->maximized = win.next_maximized;
    w->minimized = win.next_suspended;
    if (state_changed && w->open) push_event((Event){.kind = EV_STATE});
    bool first = !win.configured, resized = width != win.width || height != win.height;
    win.configured = serial;
    win.width = width;
    win.height = height;
    if (resized) return announce_size();
    if (event_waiting(EV_RESIZE) || !win.pixels) return;              // confirmed with the picture that is still to come
    win.to_confirm = serial;
    if (first) show_changes();
    if (first || win.awaits_picture) return;
    confirm_size();
    wl_call(win.surface, SURFACE_COMMIT);
}

static void surface_event(WlEvent *e) {
    enum { ENTER = 0, LEAVE = 1, PREFERRED_BUFFER_SCALE = 2 };
    if (e->object != win.surface) return;                             // the pointer has a surface too
    u32 value = wl_u32(e);
    if (e->code == PREFERRED_BUFFER_SCALE) win.whole = CLAMP((int)value, 1, 10);
    for (size_t i = 0; i < wl.output_count; i++)
        if (e->code <= LEAVE && wl.outputs[i].object == value) wl.outputs[i].shows_window = e->code == ENTER;
    find_scale();
}

static void buffer_released(u32 id) {
    for (size_t i = 0; i < COUNT(win.buffers); i++) if (win.buffers[i].memory.id == id) win.buffers[i].busy = false;
    show_changes();
}

void wl_window_event(WlEvent *e) {
    switch (e->kind) {
    case WL_XDG_SURFACE: return configured(wl_u32(e));
    case WL_TOPLEVEL: return toplevel_event(e);
    case WL_SURFACE: return surface_event(e);
    case WL_BUFFER: return buffer_released(e->object);
    case WL_FRAME:
        if (e->object != win.frame) return;
        win.frame = 0;
        return show_changes();
    case WL_FRACTIONAL_SCALE:
        win.fraction = wl_i32(e);
        win.fraction = CLAMP(win.fraction, 60, 1200);
        return find_scale();
    default: return;
    }
}
