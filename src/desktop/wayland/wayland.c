// Finds out what the compositor offers and hands every event to the file that it concerns.
#include "base/error.h"
#include "base/text.h"
#include "../cursor_theme.h"
#include "wayland.h"
#include <string.h>

// ---- the globals

// The versions are the newest that this program knows; the compositor may have an older one.
static const struct {
    const char *name;
    int version;
    WaylandInterface interface;
    u32 *object;
    int *bound_version;
} WANTED[] = {
    {"wl_compositor", 6, WL_COMPOSITOR, &wayland.globals.compositor,
     &wayland.globals.compositor_version},
    {"wl_shm", 1, WL_SHM, &wayland.globals.shm, NULL},
    {"wl_seat", 8, WL_SEAT, &wayland.globals.seat, &wayland.globals.seat_version},
    {"wl_data_device_manager", 1, WL_DATA_DEVICE_MANAGER, &wayland.globals.data_device_manager,
     NULL},
    {"xdg_wm_base", 6, XDG_WM_BASE, &wayland.globals.wm_base, NULL},
    {"zxdg_decoration_manager_v1", 1, ZXDG_DECORATION_MANAGER, &wayland.globals.decoration_manager,
     NULL},
    {"wp_viewporter", 1, WP_VIEWPORTER, &wayland.globals.viewporter, NULL},
    {"wp_fractional_scale_manager_v1", 1, WP_FRACTIONAL_SCALE_MANAGER,
     &wayland.globals.fractional_scale_manager, NULL},
    {"wp_cursor_shape_manager_v1", 1, WP_CURSOR_SHAPE_MANAGER,
     &wayland.globals.cursor_shape_manager, NULL},
    {"xdg_activation_v1", 1, XDG_ACTIVATION, &wayland.globals.activation, NULL},
};

static void push_displays_event(void) {
    if (wayland.started) push_event((DesktopEvent){.kind = EV_DISPLAYS});
}

static void add_output(u32 name, int version) {
    enum { NEWEST = 2 };
    if (wayland.output_count == COUNT(wayland.outputs)) return;
    u32 object = wl_registry_bind(wayland.registry, name, "wl_output", MIN(version, NEWEST),
                                  WL_OUTPUT);
    wayland.outputs[wayland.output_count++] = (WaylandOutput){
        .name = name, .object = object, .scale = 1};
    push_displays_event();
}

static void remove_output(u32 name) {
    for (size_t i = 0; i < wayland.output_count; i++) {
        WaylandOutput *output = &wayland.outputs[i];
        if (output->name != name) continue;
        forget_object(output->object);
        *output = wayland.outputs[--wayland.output_count];
        wayland_outputs_changed();
        push_event((DesktopEvent){.kind = EV_DISPLAYS});
        return;
    }
}

static void add_global(u32 name, const char *interface, int version) {
    if (str_eq(interface, "wl_output")) add_output(name, version);
    for (size_t i = 0; i < COUNT(WANTED); i++) {
        if (!str_eq(interface, WANTED[i].name) || *WANTED[i].object) continue;
        version = MIN(version, WANTED[i].version);
        *WANTED[i].object = wl_registry_bind(wayland.registry, name, interface, version,
                                             WANTED[i].interface);
        if (WANTED[i].bound_version) *WANTED[i].bound_version = version;
    }
}

static void registry_event(WaylandEvent *e) {
    u32 name = event_uint(e);
    if (e->opcode == WL_REGISTRY_GLOBAL_REMOVE) {
        remove_output(name);
    } else if (e->opcode == WL_REGISTRY_GLOBAL) {
        const char *interface = event_string(e);
        add_global(name, interface, event_int(e));
    }
}

static void output_event(WaylandEvent *e) {
    enum { LARGEST_SCALE = 10 };
    WaylandOutput *output = NULL;
    for (size_t i = 0; i < wayland.output_count; i++)
        if (wayland.outputs[i].object == e->object) output = &wayland.outputs[i];
    if (!output) return;
    if (e->opcode == WL_OUTPUT_SCALE) {
        int scale = event_int(e);
        output->scale = CLAMP(scale, 1, LARGEST_SCALE);
    }
    if (e->opcode == WL_OUTPUT_DONE) wayland_outputs_changed();
    if (e->opcode == WL_OUTPUT_MODE) push_displays_event();
}

void wayland_output_shows_window(u32 output, bool shows) {
    for (size_t i = 0; i < wayland.output_count; i++)
        if (wayland.outputs[i].object == output) wayland.outputs[i].shows_window = shows;
}

void wayland_outputs_lost_window(void) {
    for (size_t i = 0; i < wayland.output_count; i++)
        wayland.outputs[i].shows_window = false;
}

void wayland_person_acted(u32 serial) {
    wayland.input_serial = serial;
}

// A mouse or a keyboard can come and go.
static void seat_event(WaylandEvent *e) {
    enum { HAS_POINTER = 1, HAS_KEYBOARD = 2 };
    if (e->opcode != WL_SEAT_CAPABILITIES) return;
    u32 capabilities = event_uint(e);
    if (capabilities & HAS_POINTER)
        wayland_pointer_start();
    else
        wayland_pointer_stop();
    if (capabilities & HAS_KEYBOARD)
        wayland_keyboard_start();
    else
        wayland_keyboard_stop();
}

// ---- events

static void handle_event(WaylandEvent *e) {
    switch (e->interface) {
    case WL_REGISTRY: registry_event(e); break;
    case WL_CALLBACK_SYNC: wayland.sync_callback = 0; break;
    case WL_OUTPUT: output_event(e); break;
    case WL_SEAT: seat_event(e); break;
    case WL_POINTER: wayland_pointer_event(e); break;
    case WL_KEYBOARD: wayland_keyboard_event(e); break;
    case WL_DATA_DEVICE:
    case WL_DATA_SOURCE:
    case WL_DATA_OFFER: wayland_clipboard_event(e); break;
    // "Are you alive?"
    case XDG_WM_BASE:
        if (e->opcode == XDG_WM_BASE_PING) xdg_wm_base_pong(wayland.globals.wm_base, event_uint(e));
        break;
    case WL_CALLBACK_FRAME: wayland_picture_frame_done(e->object); break;
    case WL_BUFFER: wayland_picture_buffer_released(e->object); break;
    default: wayland_window_event(e); break;
    }
}

bool wayland_handle_events(void) {
    bool any = false;
    for (WaylandEvent e; event_next(&e); any = true)
        handle_event(&e);
    return any;
}

bool wayland_round_trip(void) {
    enum { PATIENCE_MS = 5000 };
    wayland.sync_callback = wl_display_sync();
    while (wayland.sync_callback && !wayland_gone()) {
        if (!connection_wait(PATIENCE_MS)) return false;
        wayland_handle_events();
    }
    return !wayland_gone();
}

// ---- start and stop

static bool find_globals(Err *err) {
    wayland.registry = wl_display_get_registry();
    if (!wayland_round_trip()) return fail(err, "The Wayland compositor does not answer");
    enum { DAMAGE_BUFFER_SINCE = 4 };
    const WaylandGlobals *g = &wayland.globals;
    if (!g->shm || !g->wm_base || g->compositor_version < DAMAGE_BUFFER_SINCE)
        return fail(err, "The Wayland compositor is too old");
    return true;
}

bool wayland_start(Err *err) {
    if (!connection_open(err)) return false;
    if (!find_globals(err)) {
        wayland_stop();
        return false;
    }
    wayland_clipboard_start();
    // Wayland doesn't pass on what the person set; the scale comes with the window.
    desktop.settings = (DesktopSettings){.scale = 1, .double_click_ms = 400};
    choose_cursor_theme(&desktop.settings);
    // For the outputs' scales and the keyboard.
    wayland_round_trip();
    wayland.started = true;
    return true;
}

void wayland_stop(void) {
    wayland_pointer_stop();
    wayland_keyboard_stop();
    wayland_cursor_free();
    wayland_clipboard_stop();
    connection_close();
    memset(&wayland, 0, sizeof wayland);
}
