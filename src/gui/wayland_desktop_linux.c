// Finds out what the Wayland compositor offers and hands every event to the file that it concerns.
#include "wayland.h"
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

WlDesktop wl;
static u32 registry, sync_object;
static bool started;                                                  // displays that appear from now on are news

// ---------------------------------------------------------------- what there is

// The versions are the newest that this program knows; the compositor may have an older one.
static const struct { const char *name; int version; WlKind kind; u32 *object; int *got_version; } WANTED[] = {
    {"wl_compositor", 6, WL_COMPOSITOR, &wl.compositor, &wl.compositor_version},
    {"wl_shm", 1, WL_SHM, &wl.shm, NULL},
    {"wl_seat", 8, WL_SEAT, &wl.seat, &wl.seat_version},
    {"wl_data_device_manager", 1, WL_DATA_MANAGER, &wl.data_manager, NULL},
    {"xdg_wm_base", 6, WL_WM_BASE, &wl.wm_base, &wl.wm_base_version},
    {"zxdg_decoration_manager_v1", 1, WL_DECORATION_MANAGER, &wl.decorations, NULL},
    {"wp_viewporter", 1, WL_VIEWPORTER, &wl.viewporter, NULL},
    {"wp_fractional_scale_manager_v1", 1, WL_SCALE_MANAGER, &wl.scales, NULL},
    {"wp_cursor_shape_manager_v1", 1, WL_SHAPE_MANAGER, &wl.shapes, NULL},
    {"xdg_activation_v1", 1, WL_ACTIVATION, &wl.activation, NULL},
};

static u32 bind(u32 name, const char *interface, int version, WlKind kind) {
    u32 object = wl_new(kind);
    wl_begin(registry, REGISTRY_BIND);
    wl_put(name);
    wl_put_text(interface);
    wl_put((u32)version);
    wl_put(object);
    wl_end();
    return object;
}

static void registry_event(WlEvent *e) {
    enum { GLOBAL = 0, GLOBAL_REMOVE = 1, OUTPUT_VERSION = 2 };
    u32 name = wl_u32(e);
    if (e->code == GLOBAL_REMOVE) {
        for (size_t i = 0; i < wl.output_count; i++) {
            if (wl.outputs[i].name != name) continue;
            wl_forget(wl.outputs[i].object);
            wl.outputs[i] = wl.outputs[--wl.output_count];
            wl_outputs_changed();
            push_event((Event){.kind = EV_DISPLAYS});
            return;
        }
        return;
    }
    const char *interface = wl_text(e);
    int version = wl_i32(e);
    if (str_eq(interface, "wl_output") && wl.output_count < COUNT(wl.outputs)) {
        u32 object = bind(name, interface, MIN(version, OUTPUT_VERSION), WL_OUTPUT);
        wl.outputs[wl.output_count++] = (WlOutput){.name = name, .object = object, .scale = 1};
        if (started) push_event((Event){.kind = EV_DISPLAYS});
    }
    for (size_t i = 0; i < COUNT(WANTED); i++) {
        if (!str_eq(interface, WANTED[i].name) || *WANTED[i].object) continue;
        version = MIN(version, WANTED[i].version);
        *WANTED[i].object = bind(name, interface, version, WANTED[i].kind);
        if (WANTED[i].got_version) *WANTED[i].got_version = version;
    }
}

static void output_event(WlEvent *e) {
    enum { MODE = 1, DONE = 2, SCALE = 3 };
    int scale = e->code == SCALE ? wl_i32(e) : 1;
    for (size_t i = 0; i < wl.output_count; i++) {
        if (wl.outputs[i].object != e->object) continue;
        if (e->code == SCALE) wl.outputs[i].scale = CLAMP(scale, 1, 10);
        if (e->code == DONE) wl_outputs_changed();
        if (e->code == MODE && started) push_event((Event){.kind = EV_DISPLAYS});
    }
}

// ---------------------------------------------------------------- events

static void handle(WlEvent *e) {
    enum { WM_BASE_PING = 0, SEAT_CAPABILITIES = 0 };
    switch (e->kind) {
    case WL_REGISTRY: return registry_event(e);
    case WL_OUTPUT: return output_event(e);
    case WL_SYNC: sync_object = 0; return;
    case WL_WM_BASE:
        if (e->code == WM_BASE_PING) wl_call(wl.wm_base, WM_BASE_PONG, wl_u32(e));
        return;
    case WL_SEAT:
        if (e->code == SEAT_CAPABILITIES) wl_input_start(wl_u32(e));
        return;
    case WL_POINTER: case WL_KEYBOARD: return wl_input_event(e);
    case WL_DATA_DEVICE: case WL_DATA_SOURCE: case WL_DATA_OFFER: return wl_clipboard_event(e);
    default: return wl_window_event(e);
    }
}

bool wl_handle_events(void) {
    bool any = false;
    for (WlEvent e; wl_next(&e); any = true) handle(&e);
    return any;
}

bool wl_round_trip(void) {
    enum { PATIENCE_MS = 5000 };
    sync_object = wl_new(WL_SYNC);
    wl_call(1, DISPLAY_SYNC, sync_object);
    while (sync_object && !wl_gone()) {
        if (!wl_wait(PATIENCE_MS)) return false;
        wl_handle_events();
    }
    return !wl_gone();
}

// ---------------------------------------------------------------- start and stop

static bool find_globals(Err *err) {
    registry = wl_new(WL_REGISTRY);
    wl_call(1, DISPLAY_GET_REGISTRY, registry);
    if (!wl_round_trip()) return fail(err, "The Wayland compositor does not answer");
    enum { DAMAGE_BUFFER_SINCE = 4 };
    bool enough = wl.compositor && wl.compositor_version >= DAMAGE_BUFFER_SINCE && wl.shm && wl.wm_base;
    return enough || fail(err, "The Wayland compositor is too old");
}

bool wl_start(Err *err) {
    if (!wl_open(err)) return false;
    if (!find_globals(err)) {
        wl_stop();
        return false;
    }
    if (wl.data_manager && wl.seat) {
        wl.data_device = wl_new(WL_DATA_DEVICE);
        wl_call(wl.data_manager, DATA_MANAGER_GET_DEVICE, wl.data_device, wl.seat);
    }
    desktop.settings = (DesktopSettings){.scale = 1, .double_click_ms = 400};
    cursor_settings(&desktop.settings);
    const char *token = getenv("XDG_ACTIVATION_TOKEN");               // from the menu that started us
    if (token) copy_text(desktop.activation_token, sizeof desktop.activation_token, token);
    wl_round_trip();                                                  // the outputs' scales, the keyboard
    started = true;
    return true;
}

void wl_stop(void) {
    wl_input_stop();
    wl_clipboard_stop();
    wl_close();
    wl = (WlDesktop){0};
    registry = sync_object = 0;
    started = false;
}

// ---------------------------------------------------------------- shared memory

bool wl_memory_make(WlMemory *m, int width, int height, bool see_through) {
    enum { ARGB8888 = 0, XRGB8888 = 1 };
    size_t bytes = (size_t)width * (size_t)height * 4;
    int fd = memfd_create("asusdisplay-window", MFD_CLOEXEC);
    void *memory = fd < 0 || ftruncate(fd, (off_t)bytes) ? MAP_FAILED : mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (memory == MAP_FAILED) {
        if (fd >= 0) close(fd);
        return false;
    }
    u32 pool = wl_new(WL_POOL);
    *m = (WlMemory){.id = wl_new(WL_BUFFER), .pixels = memory, .width = width, .height = height, .bytes = bytes};
    wl_begin(wl.shm, SHM_CREATE_POOL);
    wl_put(pool);
    wl_put_fd(fd);
    wl_put((u32)bytes);
    wl_end();
    wl_call(pool, POOL_CREATE_BUFFER, m->id, 0, (u32)width, (u32)height, (u32)width * 4, see_through ? ARGB8888 : XRGB8888);
    wl_call(pool, POOL_DESTROY);
    close(fd);
    return true;
}

void wl_memory_free(WlMemory *m) {
    if (!m->id) return;
    wl_call(m->id, BUFFER_DESTROY);
    wl_forget(m->id);
    munmap(m->pixels, m->bytes);
    *m = (WlMemory){0};
}
