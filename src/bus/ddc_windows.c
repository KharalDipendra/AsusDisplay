// DDC/CI through dxva2: Windows frames the messages itself, so only retries, spacing and names are
// left to do here.
#include "ddc_parts.h"
#include "base/clock.h"
#include "base/console.h"
#include "base/error.h"
#include "base/str_list.h"
#include "base/text.h"
#include "base/utf16.h"
#include "system/win_display.h"
#include <highlevelmonitorconfigurationapi.h>
#include <lowlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>
#include <winerror.h>

#ifndef ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED
#define ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED 0xC0262584
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#endif

enum { CALL_SPACING_US = 50000, GET_ATTEMPTS = 3 };

struct Ddc {
    HANDLE monitor;
    HANDLE timer; // Sleep() rounds up to the 15.6 ms system tick, which would add a third to every
                  // pause
    u64 spacing_us; // quiet time between two calls
    u64 ready_at;   // in now_us() terms
};

// ---- calls

static void wait_ready(const Ddc *d) {
    u64 now = now_us();
    if (now >= d->ready_at) return;
    u64 left = d->ready_at - now;
    LARGE_INTEGER due = {.QuadPart = -(i64)(left * 10)}; // negative: relative, in 100 ns units
    if (d->timer && SetWaitableTimer(d->timer, &due, 0, NULL, NULL, FALSE))
        WaitForSingleObject(d->timer, INFINITE);
    else
        Sleep((DWORD)(left / 1000 + 1));
}
// Called after every dxva2 call. Returns the error code of a failed one, 0 otherwise.
static DWORD finish_call(Ddc *d, BOOL ok) {
    DWORD code = ok ? 0 : GetLastError();
    d->ready_at = now_us() + d->spacing_us;
    return code;
}

bool ddc_get(Ddc *d, u8 code, Vcp *out, Err *err) {
    DWORD failure = 0;
    for (int attempt = 0; attempt < GET_ATTEMPTS; attempt++) {
        DWORD current = 0, max = 0;
        wait_ready(d);
        BOOL ok = GetVCPFeatureAndVCPFeatureReply(d->monitor, code, NULL, &current, &max);
        failure = finish_call(d, ok);
        if (ok) {
            *out = (Vcp){.current = (u16)current, .max = (u16)max};
            return true;
        }
        if (failure == (DWORD)ERROR_GRAPHICS_DDCCI_VCP_NOT_SUPPORTED)
            return fail(err, "not supported by the monitor");
    }
    return fail_system(err, NULL, (int)failure);
}

bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    wait_ready(d);
    BOOL ok = SetVCPFeature(d->monitor, code, value);
    DWORD failure = finish_call(d, ok);
    return ok || fail_system(err, NULL, (int)failure);
}

char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    DWORD len = 0;
    wait_ready(d);
    BOOL ok = GetCapabilitiesStringLength(d->monitor, &len);
    DWORD failure = finish_call(d, ok);
    if (!ok) {
        fail_system(err, NULL, (int)failure);
        return NULL;
    }

    u8 *raw = arena_alloc(a, (size_t)len + 1);
    wait_ready(d);
    ok = CapabilitiesRequestAndCapabilitiesReply(d->monitor, (char *)raw, len);
    failure = finish_call(d, ok);
    if (!ok) {
        fail_system(err, NULL, (int)failure);
        return NULL;
    }
    return caps_text(a, raw, len, false);
}

void ddc_close(Ddc *d) {
    if (d->monitor) DestroyPhysicalMonitor(d->monitor);
    if (d->timer) CloseHandle(d->timer);
    d->monitor = d->timer = NULL;
}

// ---- names

typedef struct {
    const char *gdi_name, *friendly;
    Edid edid;
    bool has_edid;
} TargetName;

// The target's device path reads \\?\DISPLAY#AUS27B1#5&1234&0&UID4352#{guid}; its second and third
// parts name the registry key.
static bool registry_edid(Arena *a, const char *device_path, Edid *out) {
    StrList parts = str_split(a, device_path, '#');
    if (parts.len < 3) return false;
    const char *key = str_fmt(a,
                              "SYSTEM\\CurrentControlSet\\Enum\\DISPLAY\\%s\\%s\\Device Parameters",
                              parts.at[1], parts.at[2]);
    u8 data[512];
    DWORD size = sizeof data;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, utf16(a, key), L"EDID", RRF_RT_REG_BINARY, NULL, data,
                     &size))
        return false;
    return edid_parse(data, size, out);
}

static TargetName *target_names(Arena *a, size_t *count) {
    size_t path_count;
    DisplayPath *paths = display_paths(a, &path_count);
    TargetName *out = NEW_ARRAY(a, TargetName, path_count);
    *count = 0;
    for (size_t i = 0; i < path_count; i++) {
        const DISPLAYCONFIG_PATH_TARGET_INFO *target = &paths[i].path.targetInfo;
        DISPLAYCONFIG_TARGET_DEVICE_NAME name = {
            .header = {
                .type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,
                .size = sizeof name,
                .adapterId = target->adapterId,
                .id = target->id,
            }};
        if (DisplayConfigGetDeviceInfo(&name.header)) continue;
        TargetName *t = &out[(*count)++];
        t->gdi_name = paths[i].gdi_name;
        if (name.monitorFriendlyDeviceName[0])
            t->friendly = utf8_from16(a, name.monitorFriendlyDeviceName);
        t->has_edid = registry_edid(a, utf8_from16(a, name.monitorDevicePath), &t->edid);
    }
    return out;
}
static TargetName name_of(const TargetName *names, size_t count, const char *gdi_name) {
    while (count--)
        if (str_eq(names[count].gdi_name, gdi_name)) return names[count];
    return (TargetName){0};
}

// ---- finding monitors

static Ddc *new_ddc(Arena *a, HANDLE monitor, double sleep_multiplier) {
    Ddc *d = NEW(a, Ddc);
    d->monitor = monitor;
    d->spacing_us = (u64)(CALL_SPACING_US * sleep_multiplier);
    // NULL before Windows 10 1803; wait_ready() then falls back to Sleep().
    d->timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    return d;
}

static PHYSICAL_MONITOR *physical_monitors(Arena *a, HMONITOR monitor, DWORD *count) {
    if (!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, count) || !*count) return NULL;
    PHYSICAL_MONITOR *list = NEW_ARRAY(a, PHYSICAL_MONITOR, *count);
    return GetPhysicalMonitorsFromHMONITOR(monitor, *count, list) ? list : NULL;
}

// One desktop area shows on several monitors when they are cloned.
typedef struct {
    const char *gdi_name;
    PHYSICAL_MONITOR *monitors;
    DWORD count;
} Area;

Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    Arena scratch = {0};
    double mult = sane_sleep_multiplier(options->sleep_multiplier);
    size_t name_count, handle_count, total = 0;
    const TargetName *names = target_names(&scratch, &name_count);
    HMONITOR *handles = display_monitors(&scratch, &handle_count);
    Area *areas = NEW_ARRAY(&scratch, Area, handle_count);
    for (size_t i = 0; i < handle_count; i++) {
        MONITORINFOEXW info;
        if (!display_info(handles[i], &info)) continue;
        areas[i].gdi_name = utf8_from16(&scratch, info.szDevice);
        areas[i].monitors = physical_monitors(&scratch, handles[i], &areas[i].count);
        if (areas[i].monitors) total += areas[i].count;
    }

    Display *out = NEW_ARRAY(a, Display, total);
    size_t n = 0;
    for (const Area *area = areas; area < areas + handle_count; area++) {
        if (!area->monitors) continue;
        TargetName name = name_of(names, name_count, area->gdi_name);
        for (DWORD i = 0; i < area->count; i++) {
            Display *d = &out[n++];
            d->id = area->count > 1 ? str_fmt(a, "%s#%lu", area->gdi_name, i)
                                    : str_dup(a, area->gdi_name);
            d->os_name = str_dup(a, name.friendly);
            d->edid = name.edid;
            d->has_edid = name.has_edid;
            d->ddc = new_ddc(a, area->monitors[i].hPhysicalMonitor, mult);
            const char *shown = name.has_edid && name.edid.has_name ? name.edid.name
                                : name.friendly                     ? name.friendly
                                                                    : "unknown";
            if (options->verbose) err_fmt("%s: %s (sleep_mult=%.2f)\n", d->id, shown, mult);
        }
    }
    arena_release(&scratch);
    *count = n;
    return out;
}

char *ddc_hint(Arena *a) {
    (void)a;
    return NULL;
}
