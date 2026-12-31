#include "win_display.h"
#include "base/utf16.h"

typedef struct {
    HMONITOR *at;
    size_t len, cap;
} MonitorList;

// Called with an empty list first, so that it only counts.
static BOOL CALLBACK add_monitor(HMONITOR monitor, HDC dc, LPRECT area, LPARAM param) {
    (void)dc, (void)area;
    MonitorList *list = (MonitorList *)param;
    if (list->len < list->cap) list->at[list->len] = monitor;
    list->len++;
    return TRUE;
}

HMONITOR *display_monitors(Arena *a, size_t *count) {
    MonitorList list = {0};
    EnumDisplayMonitors(NULL, NULL, add_monitor, (LPARAM)&list);
    list = (MonitorList){.at = NEW_ARRAY(a, HMONITOR, list.len), .cap = list.len};
    EnumDisplayMonitors(NULL, NULL, add_monitor, (LPARAM)&list);
    *count = MIN(list.len, list.cap); // one may have been plugged in between the two calls
    return list.at;
}

bool display_info(HMONITOR monitor, MONITORINFOEXW *out) {
    *out = (MONITORINFOEXW){.cbSize = sizeof *out};
    return GetMonitorInfoW(monitor, (MONITORINFO *)out);
}

DisplayPath *display_paths(Arena *a, size_t *count) {
    *count = 0;
    UINT32 path_count = 0, mode_count = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count)) return NULL;
    DISPLAYCONFIG_PATH_INFO *paths = NEW_ARRAY(a, DISPLAYCONFIG_PATH_INFO, path_count);
    DISPLAYCONFIG_MODE_INFO *modes = NEW_ARRAY(a, DISPLAYCONFIG_MODE_INFO, mode_count);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths, &mode_count, modes, NULL))
        return NULL;

    DisplayPath *out = NEW_ARRAY(a, DisplayPath, path_count);
    for (UINT32 i = 0; i < path_count; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {
            .header = {
                .type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,
                .size = sizeof source,
                .adapterId = paths[i].sourceInfo.adapterId,
                .id = paths[i].sourceInfo.id,
            }};
        if (DisplayConfigGetDeviceInfo(&source.header)) continue;
        out[(*count)++] = (DisplayPath){utf8_from16(a, source.viewGdiDeviceName), paths[i]};
    }
    return out;
}
