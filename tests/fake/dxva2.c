// A dxva2.dll that answers from the files README.md describes, so the Windows programs can run
// under Wine without a monitor.
//
//   make OS=windows
//   x86_64-w64-mingw32-gcc -std=gnu11 -O2 -Wall -Wextra -DUNICODE -D_WIN32_WINNT=0x0A00 -Isrc
//       -shared -static tests/fake/dxva2.c build/windows/libasusdisplay.a -o DIR/dxva2.dll
//   FAKE_MONITORS=/tmp/desk WINEDLLOVERRIDES=dxva2=n wine DIR/asusdisplay.exe status
//
// Wine has one screen, so every .mon file is a clone on it. Windows keeps one EDID per screen: that
// of the first file in the folder.
#include "base/environment.h"
#include "base/file.h"
#include "base/number.h"
#include "base/text.h"
#include <windows.h>
#include <lowlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>
#include <stdio.h>
#include <string.h>

// What dxva2 reports when the monitor's reply is damaged, missing or a refusal.
enum {
    REPLY_MISSING = (int)0xC0262583,
    REPLY_REFUSED = (int)0xC0262584,
    REPLY_NOT_READY = (int)0xC0262585,
    REPLY_CHECKSUM = (int)0xC026258B
};

static const char *g_folder;
static StrList g_files;    // names of the .mon files; a monitor's handle is its place in this list,
                           // counted from 1
static u32 g_replies[256]; // replies given by each one, for the "every Nth" faults
static Arena g_arena;

// ---- monitor files

// Runs over the "keyword value" lines. Returns the value, with the spaces around it dropped, and
// moves *text to the next line.
static char *next_line(Arena *a, const char **text, const char *keyword) {
    while (**text) {
        size_t len = strcspn(*text, "\n"), skip = strlen(keyword);
        const char *line = *text;
        *text += len + (line[len] == '\n');
        if (len > skip && !strncmp(line, keyword, skip) && is_space(line[skip]))
            return str_trim(a, str_dupn(a, line + skip, len - skip));
    }
    return NULL;
}
static char *value_of(Arena *a, const char *text, const char *keyword) {
    return next_line(a, &text, keyword);
}

// The number behind "fault NAME", 1 for a fault without one, 0 when the monitor does not have it.
static i64 fault(Arena *a, const char *text, const char *name) {
    for (char *line; (line = next_line(a, &text, "fault"));) {
        StrList words = str_split(a, line, ' ');
        i64 n = 1;
        if (!str_eq(words.at[0], name)) continue;
        if (words.len > 1) parse_number(words.at[words.len - 1], &n);
        return n;
    }
    return 0;
}
static bool refuses(Arena *a, const char *text, BYTE code) {
    for (char *line; (line = next_line(a, &text, "fault"));)
        if (str_eqi(line, str_fmt(a, "unsupported %02X", code))) return true;
    return false;
}

static const char *file_path(Arena *a, HANDLE monitor) {
    size_t i = (size_t)monitor - 1;
    return i < g_files.len ? path_join(a, g_folder, g_files.at[i]) : NULL;
}

// Finds "vcp CODE current maximum". `from` and `to` are where the current value stands in the text,
// for writing it back.
static bool find_vcp(Arena *a, const char *text, BYTE code, i64 *current, i64 *max, size_t *from,
                     size_t *to) {
    for (const char *p = text; *p;) {
        const char *line = p;
        size_t len = strcspn(p, "\n");
        p += len + (p[len] == '\n');
        unsigned found;
        int start = 0, end = 0;
        char now[24], top[24];
        if (sscanf(str_dupn(a, line, len), "vcp %2x %n%23s%n %23s", &found, &start, now, &end, top)
                != 3
            || found != code)
            continue;
        *from = (size_t)(line - text) + (size_t)start;
        *to = (size_t)(line - text) + (size_t)end;
        return parse_number(now, current) && parse_number(top, max);
    }
    return false;
}

static void log_write(Arena *a, HANDLE monitor, BYTE code, DWORD value) {
    FILE *log = fopen(path_join(a, g_folder, "writes.log"), "ab");
    if (!log) return;
    const char *file = g_files.at[(size_t)monitor - 1];
    fprintf(log, "%.*s %02X %lu\n", (int)(strlen(file) - 4), file, code, value);
    fclose(log);
}

// ---- replies

// Opens the file and plays the faults that concern the whole monitor. Returns the text, or NULL
// with *failure set.
static char *talk_to(Arena *a, HANDLE monitor, int *failure) {
    const char *path = file_path(a, monitor);
    char *text = path ? read_text(a, path) : NULL;
    *failure = REPLY_MISSING;
    if (!text || fault(a, text, "no-reply") || fault(a, text, "off")) return NULL;
    Sleep((DWORD)fault(a, text, "slow"));
    return text;
}
static bool reply_is_damaged(Arena *a, const char *text, HANDLE monitor, int *failure) {
    u32 n = ++g_replies[(size_t)monitor & 255];
    i64 checksum = fault(a, text, "bad-checksum"), empty = fault(a, text, "empty-reply");
    if (checksum > 0 && n % checksum == 0)
        *failure = REPLY_CHECKSUM;
    else if (empty > 0 && n % empty == 0)
        *failure = REPLY_NOT_READY;
    else
        return false;
    return true;
}
static BOOL finish(Arena *a, int failure) {
    arena_release(a);
    if (failure) SetLastError((DWORD)failure);
    return !failure;
}

BOOL WINAPI GetVCPFeatureAndVCPFeatureReply(HANDLE monitor, BYTE code, LPMC_VCP_CODE_TYPE type,
                                            LPDWORD current, LPDWORD max) {
    Arena a = {0};
    int failure;
    i64 now, top;
    size_t from, to;
    char *text = talk_to(&a, monitor, &failure);
    if (!text || reply_is_damaged(&a, text, monitor, &failure)) return finish(&a, failure);
    if (refuses(&a, text, code) || !find_vcp(&a, text, code, &now, &top, &from, &to))
        return finish(&a, REPLY_REFUSED);
    if (type) *type = MC_SET_PARAMETER;
    *current = (DWORD)now;
    if (max) *max = (DWORD)top;
    return finish(&a, 0);
}

// A monitor does not answer a write, so one it ignores succeeds as well.
BOOL WINAPI SetVCPFeature(HANDLE monitor, BYTE code, DWORD value) {
    Arena a = {0};
    int failure;
    i64 now, top;
    size_t from, to;
    char *text = talk_to(&a, monitor, &failure);
    if (!text) return finish(&a, failure);
    log_write(&a, monitor, code, value);
    if (!refuses(&a, text, code) && find_vcp(&a, text, code, &now, &top, &from, &to))
        write_text(file_path(&a, monitor),
                   str_fmt(&a, "%.*s%lu%s", (int)from, text, value, text + to), NULL);
    return finish(&a, 0);
}

BOOL WINAPI GetCapabilitiesStringLength(HANDLE monitor, LPDWORD len) {
    Arena a = {0};
    int failure;
    char *text = talk_to(&a, monitor, &failure), *caps = text ? value_of(&a, text, "caps") : NULL;
    if (!caps || reply_is_damaged(&a, text, monitor, &failure)) return finish(&a, failure);
    *len = (DWORD)strlen(caps) + 1;
    return finish(&a, 0);
}
BOOL WINAPI CapabilitiesRequestAndCapabilitiesReply(HANDLE monitor, LPSTR out, DWORD len) {
    Arena a = {0};
    int failure;
    char *text = talk_to(&a, monitor, &failure), *caps = text ? value_of(&a, text, "caps") : NULL;
    if (!caps || reply_is_damaged(&a, text, monitor, &failure)) return finish(&a, failure);
    if (strlen(caps) >= len) return finish(&a, ERROR_INSUFFICIENT_BUFFER);
    memcpy(out, caps, strlen(caps) + 1);
    return finish(&a, 0);
}

// ---- monitors

BOOL WINAPI GetNumberOfPhysicalMonitorsFromHMONITOR(HMONITOR screen, LPDWORD count) {
    *count = screen == MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY)
                 ? (DWORD)g_files.len
                 : 0;
    return TRUE;
}
BOOL WINAPI GetPhysicalMonitorsFromHMONITOR(HMONITOR screen, DWORD count, LPPHYSICAL_MONITOR out) {
    (void)screen;
    for (DWORD i = 0; i < count; i++) {
        out[i].hPhysicalMonitor = (HANDLE)(size_t)(i + 1);
        wcscpy(out[i].szPhysicalMonitorDescription, L"Generic PnP Monitor");
    }
    return count <= g_files.len;
}
BOOL WINAPI DestroyPhysicalMonitor(HANDLE monitor) {
    return monitor != NULL;
}
BOOL WINAPI DestroyPhysicalMonitors(DWORD count, LPPHYSICAL_MONITOR list) {
    (void)count, (void)list;
    return TRUE;
}

// ---- EDID

static void put_descriptor(u8 *at, u8 kind, const char *text) {
    if (!text) return;
    size_t len = MIN(strlen(text), (size_t)13);
    at[3] = kind;
    memset(at + 5, ' ', 13);
    memcpy(at + 5, text, len);
    if (len < 13) at[5 + len] = '\n';
}
static void make_edid(Arena *a, const char *text, u8 out[128]) {
    memcpy(out, "\x00\xFF\xFF\xFF\xFF\xFF\xFF\x00", 8);
    const char *maker = value_of(a, text, "manufacturer");
    if (!maker || strlen(maker) != 3) maker = "AUS";
    u16 id = (u16)((maker[0] - '@') << 10 | (maker[1] - '@') << 5 | (maker[2] - '@'));
    out[8] = (u8)(id >> 8);
    out[9] = (u8)id;
    put_descriptor(out + 72, 0xFC, value_of(a, text, "name"));
    put_descriptor(out + 90, 0xFF, value_of(a, text, "serial"));
    u8 sum = 0;
    for (int i = 0; i < 127; i++)
        sum += out[i];
    out[127] = (u8)-sum;
}

// Programs read the EDID from the registry, where Wine's only screen has this key. Real Windows is
// left alone.
static void register_edid(Arena *a) {
    const char *path = file_path(a, (HANDLE)1), *text = path ? read_text(a, path) : NULL;
    HKEY key;
    if (!text || !GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) return;
    if (RegOpenKeyExW(
            HKEY_LOCAL_MACHINE,
            L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY\\Default_Monitor\\0000&0000\\Device Parameters",
            0, KEY_SET_VALUE, &key))
        return;
    u8 edid[128] = {0};
    make_edid(a, text, edid);
    if (fault(a, text, "off") || str_eq(value_of(a, text, "edid"), "none"))
        RegDeleteValueW(key, L"EDID");
    else
        RegSetValueExW(key, L"EDID", 0, REG_BINARY, edid, sizeof edid);
    RegCloseKey(key);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved);
BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved) {
    (void)self, (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    g_folder = env_get(&g_arena, "FAKE_MONITORS");
    g_files.arena = &g_arena;
    if (!g_folder) return TRUE;
    StrList all = list_dir(&g_arena, g_folder);
    for (size_t i = 0; i < all.len; i++)
        if (str_ends(all.at[i], ".mon")) list_push(&g_files, all.at[i]);
    register_edid(&g_arena);
    return TRUE;
}
