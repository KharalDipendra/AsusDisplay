// The requests that we make of the compositor's objects, with the names and arguments that the
// protocol documents give them. Those that make an object return its number.
#pragma once
#include "protocol.h"
#include "base/types.h"

// ---- the core protocol

u32 wl_display_sync(void);
u32 wl_display_get_registry(void);
u32 wl_registry_bind(u32 registry, u32 name, const char *interface_name, int version,
                     WaylandInterface interface);
u32 wl_compositor_create_surface(u32 compositor);

u32 wl_shm_create_pool(u32 shm, int fd, size_t size);
enum { WL_SHM_FORMAT_ARGB8888 = 0, WL_SHM_FORMAT_XRGB8888 = 1 };
// Starts at the pool's first byte, with rows one after the other.
u32 wl_shm_pool_create_buffer(u32 pool, int width, int height, u32 format);
void wl_shm_pool_destroy(u32 pool);
void wl_buffer_destroy(u32 buffer);

// What is set on a surface counts from the next commit on.
void wl_surface_attach(u32 surface, u32 buffer);
void wl_surface_damage_buffer(u32 surface, int x, int y, int width, int height);
// The callback tells when it is a good time for the next picture.
u32 wl_surface_frame(u32 surface);
void wl_surface_set_buffer_scale(u32 surface, int scale);
void wl_surface_commit(u32 surface);
void wl_surface_destroy(u32 surface);

u32 wl_seat_get_pointer(u32 seat);
u32 wl_seat_get_keyboard(u32 seat);
void wl_pointer_set_cursor(u32 pointer, u32 serial, u32 surface, int hot_x, int hot_y);
void wl_pointer_release(u32 pointer);
void wl_keyboard_release(u32 keyboard);

// ---- the clipboard

u32 wl_data_device_manager_create_data_source(u32 manager);
u32 wl_data_device_manager_get_data_device(u32 manager, u32 seat);
void wl_data_source_offer(u32 source, const char *mime_type);
void wl_data_source_destroy(u32 source);
void wl_data_device_set_selection(u32 device, u32 source, u32 serial);
void wl_data_offer_receive(u32 offer, const char *mime_type, int fd);
void wl_data_offer_destroy(u32 offer);

// ---- windows: xdg-shell

void xdg_wm_base_pong(u32 wm_base, u32 serial);
u32 xdg_wm_base_get_xdg_surface(u32 wm_base, u32 surface);
u32 xdg_surface_get_toplevel(u32 xdg_surface);
void xdg_surface_set_window_geometry(u32 xdg_surface, int x, int y, int width, int height);
void xdg_surface_ack_configure(u32 xdg_surface, u32 serial);
void xdg_surface_destroy(u32 xdg_surface);

void xdg_toplevel_set_title(u32 toplevel, const char *title);
void xdg_toplevel_set_app_id(u32 toplevel, const char *app_id);
void xdg_toplevel_set_min_size(u32 toplevel, int width, int height);
void xdg_toplevel_move(u32 toplevel, u32 seat, u32 serial);
// The bits together name an edge or a corner.
enum {
    XDG_TOPLEVEL_RESIZE_EDGE_TOP = 1,
    XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM = 2,
    XDG_TOPLEVEL_RESIZE_EDGE_LEFT = 4,
    XDG_TOPLEVEL_RESIZE_EDGE_RIGHT = 8,
};
void xdg_toplevel_resize(u32 toplevel, u32 seat, u32 serial, u32 edges);
void xdg_toplevel_set_maximized(u32 toplevel);
void xdg_toplevel_unset_maximized(u32 toplevel);
void xdg_toplevel_set_minimized(u32 toplevel);
void xdg_toplevel_destroy(u32 toplevel);

// ---- extensions that a compositor may lack

u32 zxdg_decoration_manager_get_toplevel_decoration(u32 manager, u32 toplevel);
enum { ZXDG_DECORATION_MODE_CLIENT_SIDE = 1 };
void zxdg_toplevel_decoration_set_mode(u32 decoration, u32 mode);
void zxdg_toplevel_decoration_destroy(u32 decoration);

u32 wp_viewporter_get_viewport(u32 viewporter, u32 surface);
void wp_viewport_set_destination(u32 viewport, int width, int height);
void wp_viewport_destroy(u32 viewport);

u32 wp_fractional_scale_manager_get_fractional_scale(u32 manager, u32 surface);
void wp_fractional_scale_destroy(u32 fractional_scale);

u32 wp_cursor_shape_manager_get_pointer(u32 manager, u32 pointer);
void wp_cursor_shape_device_set_shape(u32 device, u32 serial, u32 shape);
void wp_cursor_shape_device_destroy(u32 device);

void xdg_activation_activate(u32 activation, const char *token, u32 surface);
