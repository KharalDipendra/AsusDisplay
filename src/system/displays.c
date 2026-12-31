#include "displays.h"
#include "base/text.h"
#include <string.h>

bool same_display(const char *a, const char *b) {
    size_t length = strcspn(a, "#");
    if (strcspn(b, "#") != length) return false;
    for (size_t i = 0; i < length; i++)
        if (to_lower((u8)a[i]) != to_lower((u8)b[i])) return false;
    return true;
}

static Json *rect_json(Arena *a, ScreenRect r) {
    Json *j = json_object(a);
    json_set(j, "x", json_new_int(a, r.x));
    json_set(j, "y", json_new_int(a, r.y));
    json_set(j, "width", json_new_int(a, r.w));
    json_set(j, "height", json_new_int(a, r.h));
    return j;
}
Json *os_display_json(Arena *a, const OsDisplay *display) {
    Json *j = json_object(a);
    json_set(j, "id", json_new_str(a, display->id));
    json_set(j, "name", json_new_str(a, display->name));
    json_set(j, "bounds", rect_json(a, display->bounds));
    json_set(j, "work_area", rect_json(a, display->work_area));
    json_set(j, "width", json_new_int(a, display->width));
    json_set(j, "height", json_new_int(a, display->height));
    json_set(j, "refresh_hz", json_new_int(a, display->refresh_hz));
    json_set(j, "orientation_deg", json_new_int(a, display->orientation));
    json_set(j, "hdr_supported", json_new_bool(a, display->hdr_supported));
    json_set(j, "hdr_enabled", json_new_bool(a, display->hdr_enabled));
    json_set(j, "primary", json_new_bool(a, display->primary));
    return j;
}
