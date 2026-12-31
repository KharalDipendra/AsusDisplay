// The mouse through version 2 of the X Input extension, which reports how far a wheel or touchpad
// moved in fractions. Without it, or an older one, X's plain events do.
#include "x11.h"
#include "base/types.h"

// ---- requests and what they answer

enum { XI_SELECT_EVENTS = 46, XI_QUERY_VERSION = 47, XI_QUERY_DEVICE = 48 };
enum { XI_ALL_DEVICES = 0, XI_ALL_MASTER_DEVICES = 1 };
enum { XI_DEVICE_CHANGED = 1, XI_BUTTON_PRESS = 4, XI_BUTTON_RELEASE = 5, XI_MOTION = 6 };

// 32 bits before the point and 32 after it.
typedef struct {
    i32 integral;
    u32 frac;
} Fp3232;

static double to_double(Fp3232 value) {
    return value.integral + value.frac / 4294967296.0;
}

// Followed by the name, and then by the classes: what the device has.
typedef struct {
    u16 deviceid, use, attachment, num_classes, name_len;
    u8 enabled, unused;
} XIDeviceInfo;

// `length` counts words, the header among them.
typedef struct {
    u16 type, length, sourceid;
} XIClass;
enum { XI_VALUATOR_CLASS = 2, XI_SCROLL_CLASS = 3 };
// An axis, and where it stands.
typedef struct {
    u16 type, length, sourceid, number;
    u32 label;
    Fp3232 min, max, value;
    u32 resolution;
    u8 mode, unused[3];
} XIValuatorClass;
// That an axis scrolls.
typedef struct {
    u16 type, length, sourceid, number, scroll_type, unused;
    u32 flags;
    Fp3232 increment;
} XIScrollClass;
enum { XI_SCROLL_HORIZONTAL = 2 };

// ---- the axes

static bool is_known_device(u16 device) {
    for (size_t i = 0; i < x11.pointer.axis_count; i++)
        if (x11.pointer.axes[i].device == device) return true;
    return false;
}

static void add_axis(u16 device, const XIScrollClass *c) {
    X11Pointer *p = &x11.pointer;
    double increment = to_double(c->increment);
    if (increment == 0 || p->axis_count == COUNT(p->axes)) return;
    p->axes[p->axis_count++] = (X11ScrollAxis){.device = device,
                                               .number = c->number,
                                               .horizontal = c->scroll_type == XI_SCROLL_HORIZONTAL,
                                               .increment = increment};
}

// Reads a device and returns where the next one starts, or `end` when something is wrong with it.
static const u8 *read_device(const u8 *at, const u8 *end) {
    X11Pointer *p = &x11.pointer;
    const XIDeviceInfo *device = (const XIDeviceInfo *)at;
    if ((size_t)(end - at) < sizeof *device) return end;
    size_t name = padded(device->name_len);
    at += sizeof *device;
    if ((size_t)(end - at) < name) return end;
    at += name;

    // The classes come in any order, so the axes get their values at the end.
    double values[UINT8_MAX + 1] = {0};
    size_t first_axis = p->axis_count;
    for (int i = 0; i < device->num_classes; i++) {
        const XIClass *class = (const XIClass *)at;
        if ((size_t)(end - at) < sizeof *class) return end;
        size_t size = (size_t) class->length * 4;
        if (size < sizeof *class || size > (size_t)(end - at)) return end;
        if (class->type == XI_VALUATOR_CLASS && size >= sizeof(XIValuatorClass)) {
            const XIValuatorClass *valuator = (const XIValuatorClass *)at;
            values[valuator->number & UINT8_MAX] = to_double(valuator->value);
        }
        if (class->type == XI_SCROLL_CLASS && size >= sizeof(XIScrollClass))
            add_axis(device->deviceid, (const XIScrollClass *)at);
        at += size;
    }
    for (size_t i = first_axis; i < p->axis_count; i++)
        p->axes[i].last = values[p->axes[i].number & UINT8_MAX];
    return at;
}

// Which axes scroll, and where they stand.
static void find_axes(void) {
    u32 request = x_call(x11.extensions.xinput.major, XI_QUERY_DEVICE, XI_ALL_DEVICES);
    size_t len;
    const struct {
        X_REPLY_HEADER;
        u16 num_devices;
        u8 unused[22], devices[];
    } *reply = x_reply(request, sizeof *reply, &len);
    x11.pointer.axis_count = 0;
    x11.pointer.axes_asked = (u16)request;
    if (!reply) return;
    const u8 *at = reply->devices, *end = (const u8 *)reply + len;
    for (int i = 0; i < reply->num_devices && at < end; i++)
        at = read_device(at, end);
}

void x11_xinput2_start(void) {
    x11.pointer.known = false;
    u8 xinput = x11.extensions.xinput.major;
    if (!xinput) return;
    // 2.1 is the first that knows of smooth scrolling.
    const struct {
        X_REPLY_HEADER;
        u16 major_version, minor_version;
    } *reply = x_reply(x_call(xinput, XI_QUERY_VERSION, x_pair(2, 1)), sizeof *reply, NULL);
    if (!reply || reply->major_version != 2) return;
    find_axes();
    enum { MASKS = 1, MASK_WORDS = 1 };
    enum {
        WANTED = 1 << XI_DEVICE_CHANGED | 1 << XI_BUTTON_PRESS | 1 << XI_BUTTON_RELEASE
                 | 1 << XI_MOTION
    };
    x_call(xinput, XI_SELECT_EVENTS, x11.window.id, MASKS,
           x_pair(XI_ALL_MASTER_DEVICES, MASK_WORDS), WANTED);
}

// It may have scrolled elsewhere in the meantime.
void x11_xinput2_pointer_entered(void) {
    if (x11.pointer.axis_count) find_axes();
    x11.pointer.known = false;
}

// ---- events

// Another device moves the pointer from here on, or a device has other axes than before.
typedef struct {
    u8 type, extension;
    u16 sequence;
    u32 length;
    u16 evtype, deviceid;
    u32 time;
    u16 num_classes, sourceid;
    u8 reason;
} XIDeviceChangedEvent;
enum { XI_REASON_DEVICE_CHANGE = 2 };

// The positions are in 1/65536 of a pixel. Followed by a bit for each button that is down, a bit
// for each axis that moved, and the new values of those axes.
typedef struct {
    u8 type, extension;
    u16 sequence;
    u32 length;
    u16 evtype, deviceid;
    u32 time, detail, root, event, child;
    i32 root_x, root_y, event_x, event_y;
    u16 buttons_len, valuators_len, sourceid, unused;
    u32 flags;
    u32 base_mods, latched_mods, locked_mods, effective_mods;
    u8 base_group, latched_group, locked_group, effective_group;
} XIDeviceEvent;
// Made by the server for programs that know no smooth scrolling.
enum { XI_POINTER_EMULATED = 1 << 16 };

static void device_changed(const XIDeviceChangedEvent *e) {
    if (e->reason == XI_REASON_DEVICE_CHANGE || !is_known_device(e->sourceid)) find_axes();
}

static void button_event(const XIDeviceEvent *e) {
    // We have counted the turn of the wheel already.
    if (e->flags & XI_POINTER_EMULATED) return;
    X11Press at = {.x = e->event_x >> 16,
                   .y = e->event_y >> 16,
                   .root_x = e->root_x >> 16,
                   .root_y = e->root_y >> 16,
                   .mods = state_mods((u8)e->effective_mods)};
    x11_button(e->evtype == XI_BUTTON_PRESS, (int)e->detail, at, e->time);
}

// Each turn of a wheel comes as a movement too, mostly by nothing.
static void moved_to(int x, int y) {
    X11Pointer *p = &x11.pointer;
    if (p->known && p->x == x && p->y == y) return;
    p->known = true;
    p->x = x;
    p->y = y;
    push_event((DesktopEvent){.kind = EV_MOUSE_MOVE, .mouse = {.x = x, .y = y}});
}

// Adds to the turn of the wheel in `out` if this axis scrolls.
static void axis_moved(u16 device, int number, double value, DesktopEvent *out) {
    for (size_t i = 0; i < x11.pointer.axis_count; i++) {
        X11ScrollAxis *a = &x11.pointer.axes[i];
        if (a->device != device || a->number != number) continue;
        float lines = (float)((value - a->last) / a->increment * LINES_PER_STEP);
        a->last = value;
        if (a->horizontal)
            out->wheel.dx += lines;
        else
            out->wheel.dy -= lines; // the axis counts down the page
    }
}

static void motion_event(const XIDeviceEvent *e, size_t len) {
    int x = e->event_x >> 16, y = e->event_y >> 16;
    moved_to(x, y);
    // From before we asked where the axes stand: the answer had it in already.
    if ((i16)(e->sequence - x11.pointer.axes_asked) < 0) return;

    size_t mask_len = (size_t)e->valuators_len * 4;
    const u8 *mask = (const u8 *)(e + 1) + (size_t)e->buttons_len * 4;
    const u8 *value = mask + mask_len, *end = (const u8 *)e + len;
    DesktopEvent turn = {.kind = EV_WHEEL,
                         .wheel = {.x = x, .y = y, .mods = state_mods((u8)e->effective_mods)}};
    for (int axis = 0; axis < (int)mask_len * 8; axis++) {
        if (!(mask[axis / 8] >> axis % 8 & 1)) continue;
        if ((size_t)(end - value) < sizeof(Fp3232)) break;
        axis_moved(e->sourceid, axis, to_double(*(const Fp3232 *)value), &turn);
        value += sizeof(Fp3232);
    }
    if (turn.wheel.dx != 0 || turn.wheel.dy != 0) push_event(turn);
}

void x11_xinput2_event(const XGenericEvent *generic, size_t len) {
    if (generic->extension != x11.extensions.xinput.major) return;
    if (generic->evtype == XI_DEVICE_CHANGED) {
        device_changed((const XIDeviceChangedEvent *)generic);
        return;
    }
    const XIDeviceEvent *e = (const XIDeviceEvent *)generic;
    if (len < sizeof *e) return;
    size_t masks = ((size_t)e->buttons_len + e->valuators_len) * 4;
    if (len - sizeof *e < masks) return;
    x11.time = e->time;
    if (e->evtype == XI_MOTION)
        motion_event(e, len);
    else
        button_event(e);
}
