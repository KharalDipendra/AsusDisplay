// Puts the requests into messages. See requests.h.
#include "requests.h"

// ---- the core protocol

enum { WL_DISPLAY_SYNC = 0, WL_DISPLAY_GET_REGISTRY = 1 };

u32 wl_display_sync(void) {
    u32 callback = new_object(WL_CALLBACK_SYNC);
    request(DISPLAY_OBJECT, WL_DISPLAY_SYNC, callback);
    return callback;
}

u32 wl_display_get_registry(void) {
    u32 registry = new_object(WL_REGISTRY);
    request(DISPLAY_OBJECT, WL_DISPLAY_GET_REGISTRY, registry);
    return registry;
}

u32 wl_registry_bind(u32 registry, u32 name, const char *interface_name, int version,
                     WaylandInterface interface) {
    enum { WL_REGISTRY_BIND = 0 };
    u32 id = new_object(interface);
    request_begin(registry, WL_REGISTRY_BIND);
    request_put(name);
    request_put_string(interface_name);
    request_put((u32)version);
    request_put(id);
    request_end();
    return id;
}

u32 wl_compositor_create_surface(u32 compositor) {
    enum { WL_COMPOSITOR_CREATE_SURFACE = 0 };
    u32 surface = new_object(WL_SURFACE);
    request(compositor, WL_COMPOSITOR_CREATE_SURFACE, surface);
    return surface;
}

enum { WL_SHM_CREATE_POOL = 0 };
enum { WL_SHM_POOL_CREATE_BUFFER = 0, WL_SHM_POOL_DESTROY = 1 };
enum { WL_BUFFER_DESTROY = 0 };

u32 wl_shm_create_pool(u32 shm, int fd, size_t size) {
    u32 pool = new_object(WL_SHM_POOL);
    request_begin(shm, WL_SHM_CREATE_POOL);
    request_put(pool);
    request_put_fd(fd);
    request_put((u32)size);
    request_end();
    return pool;
}

u32 wl_shm_pool_create_buffer(u32 pool, int width, int height, u32 format) {
    enum { OFFSET = 0 };
    u32 buffer = new_object(WL_BUFFER), stride = (u32)width * 4;
    request(pool, WL_SHM_POOL_CREATE_BUFFER, buffer, OFFSET, (u32)width, (u32)height, stride,
            format);
    return buffer;
}

void wl_shm_pool_destroy(u32 pool) {
    request(pool, WL_SHM_POOL_DESTROY);
}

void wl_buffer_destroy(u32 buffer) {
    request(buffer, WL_BUFFER_DESTROY);
}

enum {
    WL_SURFACE_DESTROY = 0,
    WL_SURFACE_ATTACH = 1,
    WL_SURFACE_FRAME = 3,
    WL_SURFACE_COMMIT = 6,
    WL_SURFACE_SET_BUFFER_SCALE = 8,
    WL_SURFACE_DAMAGE_BUFFER = 9,
};

void wl_surface_attach(u32 surface, u32 buffer) {
    enum { X = 0, Y = 0 };
    request(surface, WL_SURFACE_ATTACH, buffer, X, Y);
}

void wl_surface_damage_buffer(u32 surface, int x, int y, int width, int height) {
    request(surface, WL_SURFACE_DAMAGE_BUFFER, (u32)x, (u32)y, (u32)width, (u32)height);
}

u32 wl_surface_frame(u32 surface) {
    u32 callback = new_object(WL_CALLBACK_FRAME);
    request(surface, WL_SURFACE_FRAME, callback);
    return callback;
}

void wl_surface_set_buffer_scale(u32 surface, int scale) {
    request(surface, WL_SURFACE_SET_BUFFER_SCALE, (u32)scale);
}

void wl_surface_commit(u32 surface) {
    request(surface, WL_SURFACE_COMMIT);
}

void wl_surface_destroy(u32 surface) {
    request(surface, WL_SURFACE_DESTROY);
}

enum { WL_SEAT_GET_POINTER = 0, WL_SEAT_GET_KEYBOARD = 1 };
enum { WL_POINTER_SET_CURSOR = 0, WL_POINTER_RELEASE = 1 };
enum { WL_KEYBOARD_RELEASE = 0 };

u32 wl_seat_get_pointer(u32 seat) {
    u32 pointer = new_object(WL_POINTER);
    request(seat, WL_SEAT_GET_POINTER, pointer);
    return pointer;
}

u32 wl_seat_get_keyboard(u32 seat) {
    u32 keyboard = new_object(WL_KEYBOARD);
    request(seat, WL_SEAT_GET_KEYBOARD, keyboard);
    return keyboard;
}

void wl_pointer_set_cursor(u32 pointer, u32 serial, u32 surface, int hot_x, int hot_y) {
    request(pointer, WL_POINTER_SET_CURSOR, serial, surface, (u32)hot_x, (u32)hot_y);
}

void wl_pointer_release(u32 pointer) {
    request(pointer, WL_POINTER_RELEASE);
}

void wl_keyboard_release(u32 keyboard) {
    request(keyboard, WL_KEYBOARD_RELEASE);
}

// ---- the clipboard

enum { WL_DATA_DEVICE_MANAGER_CREATE_DATA_SOURCE = 0, WL_DATA_DEVICE_MANAGER_GET_DATA_DEVICE = 1 };
enum { WL_DATA_DEVICE_SET_SELECTION = 1 };

u32 wl_data_device_manager_create_data_source(u32 manager) {
    u32 source = new_object(WL_DATA_SOURCE);
    request(manager, WL_DATA_DEVICE_MANAGER_CREATE_DATA_SOURCE, source);
    return source;
}

u32 wl_data_device_manager_get_data_device(u32 manager, u32 seat) {
    u32 device = new_object(WL_DATA_DEVICE);
    request(manager, WL_DATA_DEVICE_MANAGER_GET_DATA_DEVICE, device, seat);
    return device;
}

void wl_data_device_set_selection(u32 device, u32 source, u32 serial) {
    request(device, WL_DATA_DEVICE_SET_SELECTION, source, serial);
}

void wl_data_source_offer(u32 source, const char *mime_type) {
    enum { WL_DATA_SOURCE_OFFER = 0 };
    request_begin(source, WL_DATA_SOURCE_OFFER);
    request_put_string(mime_type);
    request_end();
}

void wl_data_source_destroy(u32 source) {
    enum { WL_DATA_SOURCE_DESTROY = 1 };
    request(source, WL_DATA_SOURCE_DESTROY);
}

void wl_data_offer_receive(u32 offer, const char *mime_type, int fd) {
    enum { WL_DATA_OFFER_RECEIVE = 1 };
    request_begin(offer, WL_DATA_OFFER_RECEIVE);
    request_put_string(mime_type);
    request_put_fd(fd);
    request_end();
}

void wl_data_offer_destroy(u32 offer) {
    enum { WL_DATA_OFFER_DESTROY = 2 };
    request(offer, WL_DATA_OFFER_DESTROY);
}

// ---- windows

enum { XDG_WM_BASE_GET_XDG_SURFACE = 2, XDG_WM_BASE_PONG = 3 };
enum {
    XDG_SURFACE_DESTROY = 0,
    XDG_SURFACE_GET_TOPLEVEL = 1,
    XDG_SURFACE_SET_WINDOW_GEOMETRY = 3,
    XDG_SURFACE_ACK_CONFIGURE = 4,
};
enum {
    XDG_TOPLEVEL_DESTROY = 0,
    XDG_TOPLEVEL_SET_TITLE = 2,
    XDG_TOPLEVEL_SET_APP_ID = 3,
    XDG_TOPLEVEL_MOVE = 5,
    XDG_TOPLEVEL_RESIZE = 6,
    XDG_TOPLEVEL_SET_MIN_SIZE = 8,
    XDG_TOPLEVEL_SET_MAXIMIZED = 9,
    XDG_TOPLEVEL_UNSET_MAXIMIZED = 10,
    XDG_TOPLEVEL_SET_MINIMIZED = 13,
};

void xdg_wm_base_pong(u32 wm_base, u32 serial) {
    request(wm_base, XDG_WM_BASE_PONG, serial);
}

u32 xdg_wm_base_get_xdg_surface(u32 wm_base, u32 surface) {
    u32 xdg_surface = new_object(XDG_SURFACE);
    request(wm_base, XDG_WM_BASE_GET_XDG_SURFACE, xdg_surface, surface);
    return xdg_surface;
}

u32 xdg_surface_get_toplevel(u32 xdg_surface) {
    u32 toplevel = new_object(XDG_TOPLEVEL);
    request(xdg_surface, XDG_SURFACE_GET_TOPLEVEL, toplevel);
    return toplevel;
}

void xdg_surface_set_window_geometry(u32 xdg_surface, int x, int y, int width, int height) {
    request(xdg_surface, XDG_SURFACE_SET_WINDOW_GEOMETRY, (u32)x, (u32)y, (u32)width, (u32)height);
}

void xdg_surface_ack_configure(u32 xdg_surface, u32 serial) {
    request(xdg_surface, XDG_SURFACE_ACK_CONFIGURE, serial);
}

void xdg_surface_destroy(u32 xdg_surface) {
    request(xdg_surface, XDG_SURFACE_DESTROY);
}

void xdg_toplevel_set_title(u32 toplevel, const char *title) {
    request_begin(toplevel, XDG_TOPLEVEL_SET_TITLE);
    request_put_string(title);
    request_end();
}

void xdg_toplevel_set_app_id(u32 toplevel, const char *app_id) {
    request_begin(toplevel, XDG_TOPLEVEL_SET_APP_ID);
    request_put_string(app_id);
    request_end();
}

void xdg_toplevel_set_min_size(u32 toplevel, int width, int height) {
    request(toplevel, XDG_TOPLEVEL_SET_MIN_SIZE, (u32)width, (u32)height);
}

void xdg_toplevel_move(u32 toplevel, u32 seat, u32 serial) {
    request(toplevel, XDG_TOPLEVEL_MOVE, seat, serial);
}

void xdg_toplevel_resize(u32 toplevel, u32 seat, u32 serial, u32 edges) {
    request(toplevel, XDG_TOPLEVEL_RESIZE, seat, serial, edges);
}

void xdg_toplevel_set_maximized(u32 toplevel) {
    request(toplevel, XDG_TOPLEVEL_SET_MAXIMIZED);
}

void xdg_toplevel_unset_maximized(u32 toplevel) {
    request(toplevel, XDG_TOPLEVEL_UNSET_MAXIMIZED);
}

void xdg_toplevel_set_minimized(u32 toplevel) {
    request(toplevel, XDG_TOPLEVEL_SET_MINIMIZED);
}

void xdg_toplevel_destroy(u32 toplevel) {
    request(toplevel, XDG_TOPLEVEL_DESTROY);
}

// ---- extensions

// Each manager's request 0 destroys it, and 1 makes the object for a window or pointer.
enum { MANAGER_GET = 1 };
enum { OBJECT_DESTROY = 0 };

u32 zxdg_decoration_manager_get_toplevel_decoration(u32 manager, u32 toplevel) {
    u32 decoration = new_object(ZXDG_TOPLEVEL_DECORATION);
    request(manager, MANAGER_GET, decoration, toplevel);
    return decoration;
}

void zxdg_toplevel_decoration_set_mode(u32 decoration, u32 mode) {
    enum { ZXDG_TOPLEVEL_DECORATION_SET_MODE = 1 };
    request(decoration, ZXDG_TOPLEVEL_DECORATION_SET_MODE, mode);
}

void zxdg_toplevel_decoration_destroy(u32 decoration) {
    request(decoration, OBJECT_DESTROY);
}

u32 wp_viewporter_get_viewport(u32 viewporter, u32 surface) {
    u32 viewport = new_object(WP_VIEWPORT);
    request(viewporter, MANAGER_GET, viewport, surface);
    return viewport;
}

void wp_viewport_set_destination(u32 viewport, int width, int height) {
    enum { WP_VIEWPORT_SET_DESTINATION = 2 };
    request(viewport, WP_VIEWPORT_SET_DESTINATION, (u32)width, (u32)height);
}

void wp_viewport_destroy(u32 viewport) {
    request(viewport, OBJECT_DESTROY);
}

u32 wp_fractional_scale_manager_get_fractional_scale(u32 manager, u32 surface) {
    u32 fractional_scale = new_object(WP_FRACTIONAL_SCALE);
    request(manager, MANAGER_GET, fractional_scale, surface);
    return fractional_scale;
}

void wp_fractional_scale_destroy(u32 fractional_scale) {
    request(fractional_scale, OBJECT_DESTROY);
}

u32 wp_cursor_shape_manager_get_pointer(u32 manager, u32 pointer) {
    u32 device = new_object(WP_CURSOR_SHAPE_DEVICE);
    request(manager, MANAGER_GET, device, pointer);
    return device;
}

void wp_cursor_shape_device_set_shape(u32 device, u32 serial, u32 shape) {
    enum { WP_CURSOR_SHAPE_DEVICE_SET_SHAPE = 1 };
    request(device, WP_CURSOR_SHAPE_DEVICE_SET_SHAPE, serial, shape);
}

void wp_cursor_shape_device_destroy(u32 device) {
    request(device, OBJECT_DESTROY);
}

void xdg_activation_activate(u32 activation, const char *token, u32 surface) {
    enum { XDG_ACTIVATION_ACTIVATE = 2 };
    request_begin(activation, XDG_ACTIVATION_ACTIVATE);
    request_put_string(token);
    request_put(surface);
    request_end();
}
