// The pointer's shape. Newer compositors draw it themselves when told what it should be; for the
// others we load it from the cursor theme.
#include "base/arena.h"
#include "../cursor_theme.h"
#include "wayland.h"
#include <string.h>

static void show_shape(Cursor c) {
    // The shapes of wp_cursor_shape_device_v1.
    static const u8 SHAPES[CURSOR_COUNT] = {
        [CURSOR_ARROW] = 1,        // default
        [CURSOR_HAND] = 4,         // pointer
        [CURSOR_TEXT] = 9,         // text
        [CURSOR_RESIZE_H] = 26,    // ew_resize
        [CURSOR_RESIZE_V] = 27,    // ns_resize
        [CURSOR_RESIZE_NWSE] = 29, // nwse_resize
        [CURSOR_RESIZE_NESW] = 28, // nesw_resize
    };
    WaylandCursor *cursor = &wayland.cursor;
    if (!cursor->shape_device)
        cursor->shape_device = wp_cursor_shape_manager_get_pointer(
            wayland.globals.cursor_shape_manager, wayland.pointer.object);
    wp_cursor_shape_device_set_shape(cursor->shape_device, wayland.pointer.enter_serial, SHAPES[c]);
}

// A buffer's sides have to be multiples of the scale, so there may be an empty margin at the right
// and the bottom.
static bool copy_image(const CursorImage *image, int scale) {
    WaylandBuffer *to = &wayland.cursor.image;
    int width = (image->width + scale - 1) / scale * scale;
    int height = (image->height + scale - 1) / scale * scale;
    shared_buffer_free(to);
    if (!shared_buffer_make(to, width, height, WL_SHM_FORMAT_ARGB8888)) return false;
    for (int y = 0; y < image->height; y++)
        memcpy(to->pixels + y * width, image->pixels + y * image->width, (size_t)image->width * 4);
    return true;
}

static void show_image(Cursor c) {
    WaylandCursor *cursor = &wayland.cursor;
    // Rather too fine than too coarse.
    float wanted = wayland.window.scale;
    int scale = MAX((int)wanted, 1);
    if ((float)scale < wanted) scale++;

    Arena a = {0};
    CursorImage image;
    bool found = cursor_load(&a, c, desktop.settings.cursor_theme,
                             desktop.settings.cursor_size * scale, &image)
                 && copy_image(&image, scale);
    arena_release(&a);
    if (!found) return;
    if (!cursor->surface)
        cursor->surface = wl_compositor_create_surface(wayland.globals.compositor);
    wl_pointer_set_cursor(wayland.pointer.object, wayland.pointer.enter_serial, cursor->surface,
                          image.hot_x / scale, image.hot_y / scale);
    wl_surface_set_buffer_scale(cursor->surface, scale);
    wl_surface_attach(cursor->surface, cursor->image.id);
    wl_surface_damage_buffer(cursor->surface, 0, 0, cursor->image.width, cursor->image.height);
    wl_surface_commit(cursor->surface);
}

void wayland_show_cursor(void) {
    WaylandCursor *cursor = &wayland.cursor;
    Cursor c = desktop.window.cursor;
    float scale = wayland.window.scale;
    if (!wayland.pointer.inside || c >= CURSOR_COUNT) return;
    if (c == cursor->shown && scale == cursor->shown_scale) return;
    cursor->shown = c;
    cursor->shown_scale = scale;
    if (wayland.globals.cursor_shape_manager)
        show_shape(c);
    else
        show_image(c);
    wayland_flush();
}

void wayland_cursor_forget(void) {
    wayland.cursor.shown = CURSOR_COUNT;
}

void wayland_cursor_pointer_gone(void) {
    u32 *device = &wayland.cursor.shape_device;
    if (*device) wp_cursor_shape_device_destroy(*device);
    forget_object(*device);
    *device = 0;
}

void wayland_cursor_free(void) {
    shared_buffer_free(&wayland.cursor.image);
}
