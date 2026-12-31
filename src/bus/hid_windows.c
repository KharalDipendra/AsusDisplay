// HID through the Windows HID API. The file handle is overlapped, because a plain ReadFile on a HID
// device waits for ever. Every transfer finishes or is cancelled before the function returns, so
// one event per device is enough.
#include "hid.h"
#include "base/text.h"
#include "base/utf16.h"
#include <windows.h>
#include <hidsdi.h>
#include <setupapi.h>
#include <stdio.h>

enum { WRITE_TIMEOUT_MS = 1000 };

static bool step_fail(const Hid *h, const char *step, DWORD code, Err *err) {
    fail_system(err, step, (int)code);
    return fail_context(err, "%s", h->path);
}

// ---- finding devices

static wchar_t *interface_path(Arena *a, HDEVINFO set, SP_DEVICE_INTERFACE_DATA *item) {
    DWORD size = 0;
    SetupDiGetDeviceInterfaceDetailW(set, item, NULL, 0, &size, NULL);
    if (size < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) return NULL;
    // One character more than asked for, so that the path is always terminated.
    SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail = arena_alloc(a, size + sizeof(wchar_t));
    detail->cbSize = sizeof *detail;
    if (!SetupDiGetDeviceInterfaceDetailW(set, item, detail, size, NULL, NULL)) return NULL;
    return detail->DevicePath;
}

static bool read_abilities(HANDLE file, HidAbilities *out) {
    PHIDP_PREPARSED_DATA data;
    HIDP_CAPS caps;
    if (!HidD_GetPreparsedData(file, &data)) return false;
    bool ok = HidP_GetCaps(data, &caps) == HIDP_STATUS_SUCCESS;
    HidD_FreePreparsedData(data);
    if (!ok) return false;
    *out = (HidAbilities){
        .page = caps.UsagePage,
        .usage = caps.Usage,
        .output_len = caps.OutputReportByteLength,
        .feature_len = caps.FeatureReportByteLength,
    };
    return true;
}

// Checks the opened device against the filter and fills in what is known about it.
static bool identify(Arena *a, Hid *h, const HidFilter *f) {
    HIDD_ATTRIBUTES id = {.Size = sizeof id};
    HidAbilities abilities;
    if (!HidD_GetAttributes(h->file, &id) || id.VendorID != f->vid || id.ProductID != f->pid)
        return false;
    if (!read_abilities(h->file, &abilities) || !hid_fits(f, &abilities)) return false;
    wchar_t serial[128] = {0};
    if (HidD_GetSerialNumberString(h->file, serial, sizeof serial - sizeof *serial))
        copy_text(h->serial, sizeof h->serial, str_trim(a, utf8_from16(a, serial)));
    return true;
}

static bool open_device(Arena *a, const wchar_t *path, const HidFilter *f, Hid *out) {
    Hid h = {0};
    h.file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (h.file == INVALID_HANDLE_VALUE) return false;
    h.event = CreateEventW(NULL, TRUE, FALSE, NULL);
    copy_text(h.path, sizeof h.path, utf8_from16(a, path));
    if (!h.event || !identify(a, &h, f)) {
        hid_close(&h);
        return false;
    }
    *out = h;
    return true;
}

size_t hid_find(const HidFilter *f, Hid *out, size_t max) {
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO set = SetupDiGetClassDevsW(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return 0;
    char wanted[24];
    snprintf(wanted, sizeof wanted, "vid_%04x&pid_%04x", f->vid, f->pid);
    Arena a = {0};
    size_t n = 0;
    SP_DEVICE_INTERFACE_DATA item = {.cbSize = sizeof item};
    for (DWORD i = 0; n < max && SetupDiEnumDeviceInterfaces(set, NULL, &guid, i, &item); i++) {
        const wchar_t *path = interface_path(&a, set, &item);
        // The path names vendor and product, so nothing else has to be opened.
        if (path && str_findi(utf8_from16(&a, path), wanted) && open_device(&a, path, f, &out[n]))
            n++;
    }
    SetupDiDestroyDeviceInfoList(set);
    arena_release(&a);
    return n;
}

void hid_close(Hid *h) {
    if (h->file) CloseHandle(h->file);
    if (h->event) CloseHandle(h->event);
    h->file = h->event = NULL;
}

// ---- input and output reports

// Waits for a transfer that is under way. Returns the bytes moved, 0 on timeout, -1 on error.
static int finish(Hid *h, OVERLAPPED *io, u32 timeout_ms, Err *err) {
    DWORD n = 0, state = WaitForSingleObject(h->event, timeout_ms);
    if (state == WAIT_OBJECT_0) {
        if (GetOverlappedResult(h->file, io, &n, TRUE)) return (int)n;
        step_fail(h, "overlapped I/O failed", GetLastError(), err);
        return -1;
    }
    // The device may still answer between the timeout and the cancellation; that report counts.
    CancelIoEx(h->file, io);
    bool moved = GetOverlappedResult(h->file, io, &n, TRUE) && n;
    if (state != WAIT_TIMEOUT) {
        fail(err, "%s: WaitForSingleObject failed", h->path);
        return -1;
    }
    if (moved) return (int)n;
    fail(err, "%s: HID I/O timed out", h->path);
    return 0;
}

bool hid_write(Hid *h, const u8 *report, size_t len, Err *err) {
    OVERLAPPED io = {.hEvent = h->event};
    if (WriteFile(h->file, report, (DWORD)len, NULL, &io)) return true;
    DWORD code = GetLastError();
    if (code != ERROR_IO_PENDING) return step_fail(h, "WriteFile failed", code, err);
    int n = finish(h, &io, WRITE_TIMEOUT_MS, err);
    if (n <= 0) return false;
    return (size_t)n >= len || fail(err, "%s: short HID write (%d/%zu bytes)", h->path, n, len);
}

int hid_read(Hid *h, u8 *buf, size_t len, u32 timeout_ms, Err *err) {
    OVERLAPPED io = {.hEvent = h->event};
    if (!ReadFile(h->file, buf, (DWORD)len, NULL, &io)) {
        DWORD code = GetLastError();
        if (code != ERROR_IO_PENDING) {
            step_fail(h, "ReadFile failed", code, err);
            return -1;
        }
    }
    return finish(h, &io, MIN(timeout_ms, INFINITE - 1), err);
}

void hid_flush(Hid *h) {
    HidD_FlushQueue(h->file);
}

// ---- control pipe

bool hid_set_output(Hid *h, const u8 *report, size_t len, Err *err) {
    return HidD_SetOutputReport(h->file, (void *)report, (ULONG)len)
           || step_fail(h, "HidD_SetOutputReport failed", GetLastError(), err);
}
bool hid_set_feature(Hid *h, const u8 *report, size_t len, Err *err) {
    return HidD_SetFeature(h->file, (void *)report, (ULONG)len)
           || step_fail(h, "HidD_SetFeature failed", GetLastError(), err);
}
bool hid_get_feature(Hid *h, u8 *report, size_t len, Err *err) {
    return HidD_GetFeature(h->file, report, (ULONG)len)
           || step_fail(h, "HidD_GetFeature failed", GetLastError(), err);
}
