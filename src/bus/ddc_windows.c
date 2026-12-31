// DDC/CI through dxva2: Windows frames the messages itself, so only retries, spacing and names are
// left to do here.
#include "ddc.h"
#include "base/clock.h"
#include "base/console.h"
#include "base/str_list.h"
#include "base/text.h"
#include "base/utf16.h"
#include "base/win_display.h"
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

// The quiet time monitors need between two messages, before the user's multiplier.
enum { CALL_SPACING_US = 50000 };
enum { GET_ATTEMPTS = 3 };

struct Ddc {
    HANDLE monitor;
    // Sleep() rounds up to the 15.6 ms system tick, which would add a third to every pause. NULL
    // before Windows 10 1803, which has no precise timers.
    HANDLE timer;
    u64 spacing_us;
    u64 ready_at; // no call before this time, in now_us() terms
    bool is_silent;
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
    d->is_silent = false;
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
    d->is_silent = true;
    return fail_system(err, NULL, (int)failure);
}

bool ddc_is_silent(const Ddc *d) {
    return d->is_silent;
}

bool ddc_set(Ddc *d, u8 code, u16 value, Err *err) {
    wait_ready(d);
    BOOL ok = SetVCPFeature(d->monitor, code, value);
    DWORD failure = finish_call(d, ok);
    return ok || fail_system(err, NULL, (int)failure);
}

static bool caps_length(Ddc *d, DWORD *len, Err *err) {
    wait_ready(d);
    BOOL ok = GetCapabilitiesStringLength(d->monitor, len);
    DWORD failure = finish_call(d, ok);
    return ok || fail_system(err, NULL, (int)failure);
}
static bool read_caps(Ddc *d, u8 *out, DWORD len, Err *err) {
    wait_ready(d);
    BOOL ok = CapabilitiesRequestAndCapabilitiesReply(d->monitor, (char *)out, len);
    DWORD failure = finish_call(d, ok);
    return ok || fail_system(err, NULL, (int)failure);
}
char *ddc_caps(Ddc *d, Arena *a, Err *err) {
    DWORD len = 0;
    if (!caps_length(d, &len, err)) return NULL;
    u8 *raw = arena_alloc(a, (size_t)len + 1);
    return read_caps(d, raw, len, err) ? caps_text(a, raw, len, false) : NULL;
}

void ddc_close(Ddc *d) {
    if (d->monitor) DestroyPhysicalMonitor(d->monitor);
    if (d->timer) CloseHandle(d->timer);
    d->monitor = d->timer = NULL;
}

void ddc_set_sleep_multiplier(Ddc *d, double multiplier) {
    d->spacing_us = (u64)(CALL_SPACING_US * sane_sleep_multiplier(multiplier));
}

// ---- names

// What Windows knows about the monitor that shows one desktop area.
typedef struct {
    const char *gdi_name; // of the area: "\\\\.\\DISPLAY1"
    const char *friendly;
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
    u8 data[4 * EDID_LEN]; // room for extension blocks
    DWORD size = sizeof data;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, utf16(a, key), L"EDID", RRF_RT_REG_BINARY, NULL, data,
                     &size))
        return false;
    return edid_parse(data, size, out);
}

static bool target_name(Arena *a, const DisplayPath *path, TargetName *out) {
    const DISPLAYCONFIG_PATH_TARGET_INFO *target = &path->path.targetInfo;
    DISPLAYCONFIG_TARGET_DEVICE_NAME name = {.header = {
                                                 .type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,
                                                 .size = sizeof name,
                                                 .adapterId = target->adapterId,
                                                 .id = target->id,
                                             }};
    if (DisplayConfigGetDeviceInfo(&name.header)) return false;
    *out = (TargetName){.gdi_name = path->gdi_name};
    if (name.monitorFriendlyDeviceName[0])
        out->friendly = utf8_from16(a, name.monitorFriendlyDeviceName);
    out->has_edid = registry_edid(a, utf8_from16(a, name.monitorDevicePath), &out->edid);
    return true;
}

typedef struct {
    TargetName *at;
    size_t count;
} TargetNames;

static TargetNames target_names(Arena *a) {
    size_t path_count;
    DisplayPath *paths = display_paths(a, &path_count);
    TargetNames out = {.at = NEW_ARRAY(a, TargetName, path_count)};
    for (size_t i = 0; i < path_count; i++)
        if (target_name(a, &paths[i], &out.at[out.count])) out.count++;
    return out;
}
// The last one wins when a cloned area has several. Empty if there is none.
static TargetName name_of(const TargetNames *names, const char *gdi_name) {
    for (size_t i = names->count; i--;)
        if (str_eq(names->at[i].gdi_name, gdi_name)) return names->at[i];
    return (TargetName){0};
}

// ---- finding monitors

// A part of the desktop. It shows on several monitors when they are cloned.
typedef struct {
    const char *gdi_name;
    PHYSICAL_MONITOR *monitors;
    DWORD count;
} Area;

static void find_area(Arena *a, HMONITOR handle, Area *out) {
    MONITORINFOEXW info;
    DWORD count;
    if (!display_info(handle, &info)) return;
    if (!GetNumberOfPhysicalMonitorsFromHMONITOR(handle, &count) || !count) return;
    PHYSICAL_MONITOR *monitors = NEW_ARRAY(a, PHYSICAL_MONITOR, count);
    if (!GetPhysicalMonitorsFromHMONITOR(handle, count, monitors)) return;
    *out = (Area){utf8_from16(a, info.szDevice), monitors, count};
}

static Ddc *new_ddc(Arena *a, HANDLE monitor, double sleep_multiplier) {
    Ddc *d = NEW(a, Ddc);
    d->monitor = monitor;
    ddc_set_sleep_multiplier(d, sleep_multiplier);
    d->timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                      TIMER_ALL_ACCESS);
    return d;
}

static Display new_display(Arena *a, const Area *area, DWORD index, const TargetName *name,
                           double sleep_multiplier) {
    return (Display){
        .id = area->count > 1 ? str_fmt(a, "%s#%lu", area->gdi_name, index)
                              : str_dup(a, area->gdi_name),
        .os_name = str_dup(a, name->friendly),
        .edid = name->edid,
        .has_edid = name->has_edid,
        .ddc = new_ddc(a, area->monitors[index].hPhysicalMonitor, sleep_multiplier),
    };
}

static void report_display(const Display *d, double sleep_multiplier) {
    const char *name = "unknown";
    if (d->os_name) name = d->os_name;
    if (d->has_edid && d->edid.has_name) name = d->edid.name;
    err_fmt("%s: %s (sleep_mult=%.2f)\n", d->id, name, sleep_multiplier);
}

Display *ddc_find(Arena *a, const DdcOptions *options, size_t *count) {
    Arena scratch = {0};
    double sleep_multiplier = sane_sleep_multiplier(options->sleep_multiplier);
    TargetNames names = target_names(&scratch);
    size_t area_count, total = 0;
    HMONITOR *handles = display_monitors(&scratch, &area_count);
    Area *areas = NEW_ARRAY(&scratch, Area, area_count);
    for (size_t i = 0; i < area_count; i++) {
        find_area(&scratch, handles[i], &areas[i]);
        total += areas[i].count;
    }

    Display *out = NEW_ARRAY(a, Display, total);
    size_t n = 0;
    for (const Area *area = areas; area < areas + area_count; area++) {
        if (!area->count) continue;
        TargetName name = name_of(&names, area->gdi_name);
        for (DWORD i = 0; i < area->count; i++) {
            Display *d = &out[n++];
            *d = new_display(a, area, i, &name, sleep_multiplier);
            if (options->verbose) report_display(d, sleep_multiplier);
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
