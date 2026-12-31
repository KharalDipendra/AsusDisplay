#include "os_controls.h"

// Monitors use both the standard numbers and ASUS's own.
int orientation_degrees(u16 vcp_value) {
    switch (vcp_value & 0xFF) {
    case 1: case 0xF1: return 0;
    case 2: case 0xF3: return 90;
    case 3: case 0xF2: return 180;
    case 4: case 0xF0: return 270;
    default: return -1;
    }
}

static Json *rect_json(Arena *a, ScreenRect r) {
    Json *j = json_object(a);
    json_set(j, "x", json_new_int(a, r.x));
    json_set(j, "y", json_new_int(a, r.y));
    json_set(j, "width", json_new_int(a, r.w));
    json_set(j, "height", json_new_int(a, r.h));
    return j;
}
Json *os_display_json(Arena *a, const OsDisplay *d) {
    Json *j = json_object(a);
    json_set(j, "id", json_new_str(a, d->id));
    json_set(j, "name", json_new_str(a, d->name));
    json_set(j, "bounds", rect_json(a, d->bounds));
    json_set(j, "work_area", rect_json(a, d->work_area));
    json_set(j, "width", json_new_int(a, d->width));
    json_set(j, "height", json_new_int(a, d->height));
    json_set(j, "refresh_hz", json_new_int(a, d->refresh_hz));
    json_set(j, "orientation_deg", json_new_int(a, d->orientation));
    json_set(j, "hdr_supported", json_new_bool(a, d->hdr_supported));
    json_set(j, "hdr_enabled", json_new_bool(a, d->hdr_enabled));
    json_set(j, "primary", json_new_bool(a, d->primary));
    return j;
}
