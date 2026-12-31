// Windows half of base.h: time, files, child processes, output and threads, straight on Win32.
#include "base.h"
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>

// ---------------------------------------------------------------- UTF-16

wchar_t *utf16(Arena *a, const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = NEW_ARRAY(a, wchar_t, n + 1);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}
char *utf8_from16n(Arena *a, const wchar_t *w, size_t n) {
    int len = n ? WideCharToMultiByte(CP_UTF8, 0, w, (int)n, NULL, 0, NULL, NULL) : 0;
    char *s = arena_alloc(a, (size_t)len + 1);
    if (len) WideCharToMultiByte(CP_UTF8, 0, w, (int)n, s, len, NULL, NULL);
    return s;
}
char *utf8_from16(Arena *a, const wchar_t *w) { return utf8_from16n(a, w, wcslen(w)); }

char *win_error_text(Arena *a, u32 code) {
    wchar_t text[512];
    DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, text, COUNT(text), NULL);
    while (n && (text[n - 1] <= ' ')) n--;
    return n ? utf8_from16n(a, text, n) : str_fmt(a, "error 0x%08X", code);
}
static bool win_fail(Err *err, DWORD code) {
    Arena t = {0};
    fail(err, "%s (os error %lu)", win_error_text(&t, code), code);
    arena_release(&t);
    return false;
}

// Win32 calls take a path converted on the stack-like scratch arena of the calling thread.
static _Thread_local Arena t_scratch;
// From about 260 characters on Windows wants a path to be complete and to begin with \\?\ or, on a server, \\?\UNC\.
static const wchar_t *long_path(const char *path) {
    enum { SHORT_ENOUGH = 248 };
    wchar_t *given = utf16(&t_scratch, path);
    if (wcslen(given) < SHORT_ENOUGH || !wcsncmp(given, L"\\\\?\\", 4)) return given;
    static const wchar_t SERVER[] = L"\\\\?\\UNC\\", DISK[] = L"\\\\?\\";
    DWORD room = GetFullPathNameW(given, 0, NULL, NULL);
    wchar_t *full = NEW_ARRAY(&t_scratch, wchar_t, room + 1), *all = NEW_ARRAY(&t_scratch, wchar_t, room + COUNT(SERVER));
    if (!room || !GetFullPathNameW(given, room, full, NULL)) return given;
    bool on_server = full[0] == '\\' && full[1] == '\\';
    wcscpy(all, on_server ? SERVER : DISK);
    return wcscat(all, on_server ? full + 2 : full);
}
static const wchar_t *wide_path(const char *path) {
    arena_reset(&t_scratch);
    return long_path(path);
}

// ---------------------------------------------------------------- time

u64 now_us(void) {
    static LARGE_INTEGER freq;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (u64)(t.QuadPart / freq.QuadPart * 1000000 + t.QuadPart % freq.QuadPart * 1000000 / freq.QuadPart);
}
u64 now_ms(void) { return now_us() / 1000; }
i64 unix_time(void) {
    FILETIME f;
    GetSystemTimeAsFileTime(&f);
    return (i64)(((u64)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000000) - 11644473600;
}
void sleep_ms(u32 ms) { Sleep(ms); }
LocalTime local_time(void) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return (LocalTime){t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wDayOfWeek};
}

// ---------------------------------------------------------------- files

bool read_bytes(Arena *a, const char *path, Bytes *out, Err *err) {
    HANDLE f = CreateFileW(wide_path(path), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return win_fail(err, GetLastError());
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart < 1 << 30;
    u8 *buf = arena_alloc(a, ok ? (size_t)size.QuadPart + 1 : 1);
    size_t len = 0;
    while (ok && len < (size_t)size.QuadPart) {
        DWORD n = 0;
        ok = ReadFile(f, buf + len, (DWORD)((size_t)size.QuadPart - len), &n, NULL);
        if (!n) break;
        len += n;
    }
    DWORD code = GetLastError();
    CloseHandle(f);
    if (!ok) return win_fail(err, code);
    *out = (Bytes){buf, len};
    return true;
}
char *read_text(Arena *a, const char *path) {
    Bytes b;
    return read_bytes(a, path, &b, NULL) ? (char *)b.ptr : NULL;
}
bool write_bytes(const char *path, const void *data, size_t len, Err *err) {
    HANDLE f = CreateFileW(wide_path(path), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return win_fail(err, GetLastError());
    DWORD n = 0;
    bool ok = WriteFile(f, data, (DWORD)len, &n, NULL) && n == len;
    DWORD code = GetLastError();
    CloseHandle(f);
    return ok || win_fail(err, code);
}
bool write_text(const char *path, const char *text, Err *err) { return write_bytes(path, text, strlen(text), err); }
bool write_atomic(const char *path, const void *data, size_t len, bool private_file, Err *err) {
    (void)private_file;  // files under %APPDATA% are already readable by this user only
    Arena t = {0};
    char *temp = str_fmt(&t, "%s.%lu.tmp", path, GetCurrentProcessId());
    bool ok = write_bytes(temp, data, len, err);
    if (ok && !rename_file(temp, path)) { ok = win_fail(err, GetLastError()); remove_file(temp); }
    arena_release(&t);
    return ok;
}
bool save_text(const char *path, const char *text, Err *err) {
    DWORD at = GetFileAttributesW(wide_path(path));
    // A new file has nothing to lose. A link, a device and a file that must not change are written in place, or refuse it.
    DWORD in_place = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_READONLY;
    if (at == INVALID_FILE_ATTRIBUTES || at & in_place) return write_text(path, text, err);
    // Another program may hold the file open, or no new file may be made in the folder.
    return write_atomic(path, text, strlen(text), false, NULL) || write_text(path, text, err);
}
bool path_exists(const char *path) { return GetFileAttributesW(wide_path(path)) != INVALID_FILE_ATTRIBUTES; }
bool path_is_dir(const char *path) {
    DWORD at = GetFileAttributesW(wide_path(path));
    return at != INVALID_FILE_ATTRIBUTES && at & FILE_ATTRIBUTE_DIRECTORY;
}
bool path_is_file(const char *path) { return path_exists(path) && !path_is_dir(path); }
// The first folder on the way that cannot be created has the real reason.
static bool make_dir(const wchar_t *path, bool last, Err *err) {
    if (CreateDirectoryW(path, NULL)) return true;
    DWORD code = GetLastError(), at = GetFileAttributesW(path);
    return (at != INVALID_FILE_ATTRIBUTES && (!last || at & FILE_ATTRIBUTE_DIRECTORY)) || win_fail(err, code);
}
bool make_dirs(const char *path, Err *err) {
    Arena t = {0};
    wchar_t *w = utf16(&t, path);
    bool ok = true;
    for (wchar_t *c = w; ok && *c; c++)
        if ((*c == '\\' || *c == '/') && c > w && c[-1] != ':') { wchar_t sep = *c; *c = 0; ok = make_dir(w, false, err); *c = sep; }
    ok = ok && make_dir(w, true, err);
    arena_release(&t);
    return ok || fail_context(err, "%s", path);
}
bool remove_file(const char *path) { return DeleteFileW(wide_path(path)); }
bool rename_file(const char *from, const char *to) {
    arena_reset(&t_scratch);
    return MoveFileExW(long_path(from), long_path(to), MOVEFILE_REPLACE_EXISTING);
}
char *path_join(Arena *a, const char *dir, const char *name) { return str_fmt(a, "%s%s%s", dir, str_ends(dir, "\\") || str_ends(dir, "/") ? "" : "\\", name); }
const char *path_name(const char *path) {
    const char *name = path;
    for (; *path; path++) if (*path == '\\' || *path == '/') name = path + 1;
    return name;
}
static int by_text(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
StrList list_dir(Arena *a, const char *path) {
    StrList l = {.arena = a};
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW(utf16(a, path_join(a, path, "*")), &d);
    if (h == INVALID_HANDLE_VALUE) return l;
    do if (wcscmp(d.cFileName, L".") && wcscmp(d.cFileName, L"..")) list_push(&l, utf8_from16(a, d.cFileName)); while (FindNextFileW(h, &d));
    FindClose(h);
    if (l.len) qsort(l.at, l.len, sizeof *l.at, by_text);
    return l;
}
const char *env_get(Arena *a, const char *name) {
    wchar_t *w = utf16(a, name);
    DWORD n = GetEnvironmentVariableW(w, NULL, 0);
    if (n <= 1) return NULL;
    wchar_t *v = NEW_ARRAY(a, wchar_t, n);
    n = GetEnvironmentVariableW(w, v, n);
    return n ? utf8_from16(a, v) : NULL;
}
// The arguments C hands to main() have lost every character outside the system's code page, so the original line is read again.
const char *const *program_arguments(Arena *a, int *count, char **unused UNUSED) {
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), count);
    if (!wide) *count = 0;
    const char **words = NEW_ARRAY(a, const char *, *count + 1);
    for (int i = 0; i < *count; i++) words[i] = utf8_from16(a, wide[i]);
    LocalFree(wide);
    return words;
}

char *exe_path(Arena *a) {
    wchar_t p[4096];
    DWORD n = GetModuleFileNameW(NULL, p, COUNT(p));
    return n && n < COUNT(p) ? utf8_from16(a, p) : NULL;
}
char *temp_dir(Arena *a) {
    wchar_t p[MAX_PATH + 1];
    DWORD n = GetTempPathW(COUNT(p), p);
    if (n && p[n - 1] == '\\') p[n - 1] = 0;
    return n ? utf8_from16(a, p) : str_dup(a, "C:\\Windows\\Temp");
}
bool random_bytes(void *out, size_t n) { return BCryptGenRandom(NULL, out, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0; }

// ---------------------------------------------------------------- child processes

bool program_exists(const char *name) {
    arena_reset(&t_scratch);
    return SearchPathW(NULL, utf16(&t_scratch, name), L".exe", 0, NULL, NULL) != 0;
}

// Quotes one argument the way CommandLineToArgvW and the C runtime read it back.
static void quote_arg(Buf *b, const char *arg) {
    if (*arg && !arg[strcspn(arg, " \t\"")]) { buf_puts(b, arg); return; }
    buf_putc(b, '"');
    for (;; arg++) {
        size_t slashes = strspn(arg, "\\");
        arg += slashes;
        size_t count = !*arg ? slashes * 2 : *arg == '"' ? slashes * 2 + 1 : slashes;
        while (count--) buf_putc(b, '\\');
        if (!*arg) break;
        buf_putc(b, *arg);
    }
    buf_putc(b, '"');
}
static wchar_t *command_line(Arena *a, const char *const *argv) {
    Buf b = {.arena = a};
    for (size_t i = 0; argv[i]; i++) { if (i) buf_putc(&b, ' '); quote_arg(&b, argv[i]); }
    return utf16(a, buf_str(&b));
}
static bool create_process(Arena *a, const char *const *argv, HANDLE out, DWORD flags, PROCESS_INFORMATION *p) {
    STARTUPINFOW s = {.cb = sizeof s, .dwFlags = out ? STARTF_USESTDHANDLES : 0, .hStdOutput = out};
    return CreateProcessW(NULL, command_line(a, argv), NULL, NULL, out != NULL, CREATE_NO_WINDOW | flags, NULL, NULL, &s, p);
}

typedef struct { HANDLE pipe; Buf out; } PipeReader;
static void read_pipe(void *arg) {
    PipeReader *r = arg;
    char chunk[4096];
    for (DWORD n; ReadFile(r->pipe, chunk, sizeof chunk, &n, NULL) && n;) buf_putn(&r->out, chunk, n);
}

ProcResult proc_run(Arena *a, const char *const *argv, u32 timeout_ms) {
    ProcResult r = {-1, ""};
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &inherit, 0)) return r;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    PROCESS_INFORMATION p;
    bool started = create_process(a, argv, wr, 0, &p);
    CloseHandle(wr);
    if (!started) { CloseHandle(rd); return r; }
    Arena own = {0};  // the reader thread must not share the caller's arena
    PipeReader reader = {rd, {.arena = &own}};
    Thread t;
    bool reading = thread_start(&t, read_pipe, &reader);
    bool done = WaitForSingleObject(p.hProcess, timeout_ms ? timeout_ms : INFINITE) == WAIT_OBJECT_0;
    if (!done) TerminateProcess(p.hProcess, 1);
    if (reading) thread_join(t);
    DWORD code = 1;
    if (done && GetExitCodeProcess(p.hProcess, &code)) r.code = (int)code;
    r.out = str_dup(a, buf_str(&reader.out));
    arena_release(&own);
    CloseHandle(rd);
    CloseHandle(p.hThread);
    CloseHandle(p.hProcess);
    return r;
}
bool proc_spawn(const char *const *argv, Err *err) {
    Arena t = {0};
    PROCESS_INFORMATION p;
    bool ok = create_process(&t, argv, NULL, 0, &p);
    if (ok) { CloseHandle(p.hThread); CloseHandle(p.hProcess); }
    else win_fail(err, GetLastError());
    arena_release(&t);
    return ok;
}

// ---------------------------------------------------------------- output

static struct { char data[1 << 16]; size_t len; bool closed; } g_out;

static bool write_handle(DWORD which, const char *p, size_t len) {
    HANDLE h = GetStdHandle(which);
    DWORD mode, n;
    if (GetConsoleMode(h, &mode)) {
        Arena t = {0};
        int count = MultiByteToWideChar(CP_UTF8, 0, p, (int)len, NULL, 0);
        wchar_t *w = NEW_ARRAY(&t, wchar_t, count + 1);
        MultiByteToWideChar(CP_UTF8, 0, p, (int)len, w, count);
        bool ok = WriteConsoleW(h, w, (DWORD)count, &n, NULL);
        arena_release(&t);
        return ok;
    }
    while (len) {
        if (!WriteFile(h, p, (DWORD)len, &n, NULL) || !n) return false;
        p += n;
        len -= n;
    }
    return true;
}
bool out_flush(void) {
    if (g_out.len && !g_out.closed && !write_handle(STD_OUTPUT_HANDLE, g_out.data, g_out.len)) g_out.closed = true;
    g_out.len = 0;
    return !g_out.closed;
}
void out_puts(const char *s) {
    for (size_t n = strlen(s); n;) {
        size_t part = MIN(n, sizeof g_out.data - g_out.len);
        // Never flush in the middle of a UTF-8 character: the console conversion would break it.
        if (part < n) while (part && ((u8)s[part] & 0xC0) == 0x80) part--;
        memcpy(g_out.data + g_out.len, s, part);
        g_out.len += part;
        s += part;
        n -= part;
        if (n) out_flush();
    }
}
void out_fmt(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    Arena t = {0};
    Buf b = {.arena = &t};
    buf_vfmt(&b, fmt, args);
    out_puts(buf_str(&b));
    arena_release(&t);
    va_end(args);
}
void err_fmt(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    Arena t = {0};
    Buf b = {.arena = &t};
    buf_vfmt(&b, fmt, args);
    out_flush();
    write_handle(STD_ERROR_HANDLE, buf_str(&b), b.len);
    arena_release(&t);
    va_end(args);
}

// ---------------------------------------------------------------- threads

void mutex_init(Mutex *m) { InitializeSRWLock((SRWLOCK *)m); }
void mutex_lock(Mutex *m) { AcquireSRWLockExclusive((SRWLOCK *)m); }
void mutex_unlock(Mutex *m) { ReleaseSRWLockExclusive((SRWLOCK *)m); }
void cond_init(Cond *c) { InitializeConditionVariable((CONDITION_VARIABLE *)c); }
void cond_signal(Cond *c) { WakeConditionVariable((CONDITION_VARIABLE *)c); }
void cond_wait(Cond *c, Mutex *m, u32 timeout_ms) { SleepConditionVariableSRW((CONDITION_VARIABLE *)c, (SRWLOCK *)m, timeout_ms ? timeout_ms : INFINITE, 0); }

typedef struct { void (*fn)(void *); void *arg; } ThreadStart;
static DWORD WINAPI thread_entry(void *p) {
    ThreadStart s = *(ThreadStart *)p;
    free(p);
    s.fn(s.arg);
    arena_release(&t_scratch);
    return 0;
}
bool thread_start(Thread *t, void (*fn)(void *), void *arg) {
    ThreadStart *s = malloc(sizeof *s);
    if (!s) return false;
    *s = (ThreadStart){fn, arg};
    *t = CreateThread(NULL, 0, thread_entry, s, 0, NULL);
    if (*t) return true;
    free(s);
    return false;
}
void thread_join(Thread t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); }
void thread_detach(Thread t) { CloseHandle(t); }
