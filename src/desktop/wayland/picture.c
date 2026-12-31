// The window's pixels. The app draws into memory of its own, and what changed is copied into a
// buffer that the compositor isn't reading at the moment. The compositor says when it wants the
// next picture.
#include "wayland.h"
#include "base/types.h"
#include <stdlib.h>
#include <string.h>

static Rect whole_picture(void) {
    return (Rect){0, 0, wayland.picture.width, wayland.picture.height};
}

static bool is_empty(Rect r) {
    return r.w <= 0 || r.h <= 0;
}

// The smallest one around both.
static Rect both(Rect a, Rect b) {
    if (is_empty(a)) return b;
    if (is_empty(b)) return a;
    int x = MIN(a.x, b.x), y = MIN(a.y, b.y);
    int right = MAX(a.x + a.w, b.x + b.w), bottom = MAX(a.y + a.h, b.y + b.h);
    return (Rect){x, y, right - x, bottom - y};
}

static Rect clip(Rect r, Rect to) {
    int left = MAX(r.x, to.x), top = MAX(r.y, to.y);
    int right = MIN(r.x + r.w, to.x + to.w), bottom = MIN(r.y + r.h, to.y + to.h);
    return (Rect){left, top, right - left, bottom - top};
}

// ---- buffers

// NULL when the compositor is still reading all of them.
static PictureBuffer *free_buffer(void) {
    WaylandPicture *p = &wayland.picture;
    for (size_t i = 0; i < COUNT(p->buffers); i++) {
        PictureBuffer *b = &p->buffers[i];
        if (b->busy) continue;
        if (b->memory.id && b->memory.width == p->width && b->memory.height == p->height) return b;
        shared_buffer_free(&b->memory);
        b->stale = whole_picture();
        if (!shared_buffer_make(&b->memory, p->width, p->height, WL_SHM_FORMAT_XRGB8888))
            return NULL;
        return b;
    }
    return NULL;
}

static void copy_to_buffer(const PictureBuffer *b, Rect r) {
    const WaylandPicture *p = &wayland.picture;
    for (int y = r.y; y < r.y + r.h; y++) {
        size_t at = (size_t)y * (size_t)p->width + (size_t)r.x;
        memcpy(b->memory.pixels + at, p->pixels + at, (size_t)r.w * 4);
    }
}

// Brings a buffer up to date; the others then lack what changed.
static void fill_buffer(PictureBuffer *b) {
    WaylandPicture *p = &wayland.picture;
    copy_to_buffer(b, both(b->stale, p->changed));
    for (size_t i = 0; i < COUNT(p->buffers); i++)
        p->buffers[i].stale = both(p->buffers[i].stale, p->changed);
    b->stale = (Rect){0};
}

// ---- showing

// Tells the compositor that the next picture is the answer to its last configuration. A new scale
// alone brings no new configuration, and it is an error to acknowledge one twice.
static void confirm_size(void) {
    WaylandPicture *p = &wayland.picture;
    const WaylandWindow *win = &wayland.window;
    if (!p->to_confirm) return;
    if (p->to_confirm != p->confirmed) xdg_surface_ack_configure(win->xdg_surface, p->to_confirm);
    p->confirmed = p->to_confirm;
    p->to_confirm = 0;
    xdg_surface_set_window_geometry(win->xdg_surface, 0, 0, p->window_width, p->window_height);
    // The picture's scale, which may lag behind the window's.
    if (win->viewport)
        wp_viewport_set_destination(win->viewport, p->window_width, p->window_height);
    else
        wl_surface_set_buffer_scale(win->surface, (int)desktop.window.scale);
}

// Shows what changed, unless the compositor hasn't taken the last picture yet or is reading all
// buffers: then its answer gets us here again.
static void show_changes(void) {
    WaylandPicture *p = &wayland.picture;
    u32 surface = wayland.window.surface;
    if (!wayland.window.configured || p->frame || is_empty(p->changed)) return;
    PictureBuffer *b = free_buffer();
    if (!b) return;
    fill_buffer(b);
    b->busy = true;
    confirm_size();
    wl_surface_attach(surface, b->memory.id);
    wl_surface_damage_buffer(surface, p->changed.x, p->changed.y, p->changed.w, p->changed.h);
    p->frame = wl_surface_frame(surface);
    wl_surface_commit(surface);
    wayland_flush();
    p->changed = (Rect){0};
    p->awaited = false;
}

void wayland_picture_frame_done(u32 callback) {
    if (callback != wayland.picture.frame) return;
    wayland.picture.frame = 0;
    show_changes();
}

void wayland_picture_buffer_released(u32 buffer) {
    WaylandPicture *p = &wayland.picture;
    for (size_t i = 0; i < COUNT(p->buffers); i++)
        if (p->buffers[i].memory.id == buffer) p->buffers[i].busy = false;
    show_changes();
}

void wayland_picture_same_size(bool first) {
    WaylandPicture *p = &wayland.picture;
    // Otherwise the picture that is still to come is the answer.
    if (event_waiting(EV_RESIZE) || !p->pixels) return;
    p->to_confirm = wayland.window.configured;
    if (first) show_changes();
    if (first || p->awaited) return;
    confirm_size();
    wl_surface_commit(wayland.window.surface);
}

void wayland_picture_show_all(void) {
    wayland.picture.changed = whole_picture();
}

// ---- what the app asks

static void allocate(int width, int height) {
    WaylandPicture *p = &wayland.picture;
    free(p->pixels);
    p->pixels = new_memory((size_t)width * (size_t)height * sizeof *p->pixels);
    p->width = width;
    p->height = height;
}

void wayland_window_apply_size(Window *w, int width, int height) {
    WaylandPicture *p = &wayland.picture;
    w->width = width;
    w->height = height;
    w->scale = wayland.window.scale;
    p->window_width = wayland.window.width;
    p->window_height = wayland.window.height;
    p->to_confirm = wayland.window.configured;
    if (p->pixels && width == p->width && height == p->height) return;
    allocate(width, height);
    for (size_t i = 0; i < COUNT(p->buffers); i++)
        p->buffers[i].stale = whole_picture();
    p->changed = (Rect){0};
    p->awaited = true;
    // The new size is shown at once.
    p->frame = 0;
}

u32 *wayland_window_pixels(Window *w, int *stride) {
    WaylandPicture *p = &wayland.picture;
    if (!p->pixels) wayland_window_apply_size(w, w->width, w->height);
    *stride = p->width;
    return p->pixels;
}

void wayland_window_present(const Rect *changed, size_t count) {
    WaylandPicture *p = &wayland.picture;
    if (!count) p->changed = whole_picture();
    for (size_t i = 0; i < count; i++)
        p->changed = both(p->changed, clip(changed[i], whole_picture()));
    show_changes();
}

// ---- the end

// The pixels stay, for the next time that the window is shown.
void wayland_picture_surface_gone(void) {
    WaylandPicture *p = &wayland.picture;
    for (size_t i = 0; i < COUNT(p->buffers); i++) {
        shared_buffer_free(&p->buffers[i].memory);
        p->buffers[i] = (PictureBuffer){0};
    }
    p->to_confirm = p->confirmed = p->frame = 0;
}

void wayland_picture_free(void) {
    free(wayland.picture.pixels);
    wayland.picture = (WaylandPicture){0};
}
