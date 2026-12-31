// Start-up, the window thread, the event queue, news from the system, shortcuts and the clipboard.
#include "desktop_windows.h"
#include <stdio.h>

enum { WM_RUN = WM_APP + 1, WM_LEAVE };                               // messages to the helper window

Desktop desktop;

// Used by both threads, under `lock`.
static Mutex lock = MUTEX_INIT;
static Cond news = COND_INIT;
static EventQueue queue;
static bool woken;                                                    // desktop_wake() was called and nobody has been told yet

static HANDLE window_thread, ready, stopping;
static int running;                                                   // how many run_on_window_thread() calls are being served

// ---------------------------------------------------------------- the queue

void push_event(Event e) {
    mutex_lock(&lock);
    queue_push(&queue, e);
    cond_signal(&news);
    mutex_unlock(&lock);
}

void desktop_wake(void) {
    mutex_lock(&lock);
    woken = true;
    cond_signal(&news);
    mutex_unlock(&lock);
}

bool desktop_next_event(Event *out, int timeout_ms) {
    u64 end = now_ms() + (u64)MAX(timeout_ms, 0);
    *out = (Event){.kind = EV_NONE};
    mutex_lock(&lock);
    while (!queue_pop(&queue, out) && !woken) {
        u64 now = now_ms();
        if (timeout_ms >= 0 && now >= end) break;
        cond_wait(&news, &lock, timeout_ms < 0 ? 0 : (u32)(end - now));
    }
    if (out->kind == EV_NONE) woken = false;
    mutex_unlock(&lock);
    if (out->kind == EV_RESIZE) window_apply_size(out);
    if (out->kind == EV_DIALOG) dialog_closed();
    return true;
}

// ---------------------------------------------------------------- the window thread

typedef struct { void (*run)(void *); void *arg; HANDLE done; } Job;  // `done` is only for a posted one

void run_on_window_thread(void (*run)(void *), void *arg) {
    if (desktop.helper) SendMessageW(desktop.helper, WM_RUN, 0, (LPARAM)&(Job){.run = run, .arg = arg});
}
void run_with_com(void (*run)(void *), void *arg) {
    Job job = {run, arg, CreateEventW(NULL, FALSE, FALSE, NULL)};
    if (!job.done) return;
    if (desktop.helper && PostMessageW(desktop.helper, WM_RUN, 0, (LPARAM)&job)) WaitForSingleObject(job.done, INFINITE);
    CloseHandle(job.done);
}
static void run_job(const Job *j) {
    HANDLE done = j->done;                                            // the job is gone as soon as the other thread goes on
    running++;
    j->run(j->arg);
    running--;
    if (done) SetEvent(done);
}
bool main_thread_waits(void) { return running > 0; }

void wait_for_main_thread(HANDLE done, DWORD timeout_ms) {
    u64 end = now_ms() + timeout_ms;
    for (u64 now; (now = now_ms()) < end;) {
        if (MsgWaitForMultipleObjects(1, &done, FALSE, (DWORD)(end - now), QS_SENDMESSAGE) != WAIT_OBJECT_0 + 1) return;
        MSG m;
        PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);  // runs what was sent to us
    }
}

static bool reads_dark(void) {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD,
                 NULL, &light, &size);
    return !light;
}
static volatile LONG dark;
bool desktop_prefers_dark(void) { return dark; }
bool desktop_prefers_subpixel(void) {
    BOOL smooth = FALSE;
    UINT how = 0;
    SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0, &smooth, 0);
    SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0, &how, 0);
    return smooth && how == FE_FONTSMOOTHINGCLEARTYPE;
}

static void theme_changed(void) {
    bool now = reads_dark();
    if (InterlockedExchange(&dark, now) == now) return;
    window_follow_theme();
    push_event((Event){.kind = EV_THEME});
}

static void power_changed(WPARAM what) {
    static bool asleep;                                               // the same news can come twice
    bool sleeps = what == PBT_APMSUSPEND, wakes = what == PBT_APMRESUMEAUTOMATIC || what == PBT_APMRESUMESUSPEND;
    if ((!sleeps && !wakes) || sleeps == asleep) return;
    asleep = sleeps;
    push_event((Event){.kind = sleeps ? EV_SLEEP : EV_RESUME});
}

// Windows ends the program as soon as this message has been answered, so the app gets time to save first.
static void session_ends(void) {
    enum { PATIENCE_MS = 4000 };                                      // after 5 seconds the system would offer to kill us
    push_event((Event){.kind = EV_QUIT});
    wait_for_main_thread(stopping, PATIENCE_MS);
}

static LRESULT CALLBACK helper_procedure(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (tray_message(message, w, l)) return 0;
    switch (message) {
    case WM_RUN: run_job((const Job *)l); return 0;
    case WM_LEAVE:
        DestroyWindow(hwnd);
        PostQuitMessage(0);
        return 0;
    case WM_HOTKEY: push_event((Event){.kind = EV_HOTKEY, .id = (int)w}); return 0;
    case WM_DISPLAYCHANGE: push_event((Event){.kind = EV_DISPLAYS}); return 0;
    case WM_POWERBROADCAST: power_changed(w); return TRUE;
    case WM_ENDSESSION:
        if (w) session_ends();
        return 0;
    case WM_SETTINGCHANGE:
        if (l && !wcscmp((const wchar_t *)l, L"ImmersiveColorSet")) theme_changed();
        return 0;
    default: return DefWindowProcW(hwnd, message, w, l);
    }
}

static DWORD WINAPI window_thread_main(void *unused) {
    (void)unused;
    static const wchar_t CLASS[] = L"AsusDisplayHelper";
    RegisterClassExW(&(WNDCLASSEXW){.cbSize = sizeof(WNDCLASSEXW), .lpfnWndProc = helper_procedure, .hInstance = desktop.program,
                                    .lpszClassName = CLASS});
    // Not a message-only window: those do not hear about the taskbar, displays or the end of the session.
    desktop.helper = CreateWindowExW(WS_EX_TOOLWINDOW, CLASS, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, desktop.program, NULL);
    SetEvent(ready);
    if (!desktop.helper) return 1;
    HPOWERNOTIFY power = RegisterSuspendResumeNotification(desktop.helper, DEVICE_NOTIFY_WINDOW_HANDLE);
    for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0;) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (power) UnregisterSuspendResumeNotification(power);
    links_stop();
    return 0;
}

// ---------------------------------------------------------------- start and stop

bool desktop_start(const char *app_id, Err *err) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // fails when the program's manifest already says so
    desktop.program = GetModuleHandleW(NULL);
    MultiByteToWideChar(CP_UTF8, 0, app_id, -1, desktop.class_name, COUNT(desktop.class_name) - 1);
    if (!window_register_class(err)) return false;
    dark = reads_dark();
    ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    stopping = CreateEventW(NULL, TRUE, FALSE, NULL);
    window_thread = ready && stopping ? CreateThread(NULL, 0, window_thread_main, NULL, 0, NULL) : NULL;
    if (window_thread) WaitForSingleObject(ready, INFINITE);
    if (window_thread && desktop.helper) return true;
    desktop_stop();
    return fail(err, "Cannot start the window thread");
}

void desktop_stop(void) {
    if (stopping) SetEvent(stopping);
    if (desktop.helper) PostMessageW(desktop.helper, WM_LEAVE, 0, 0);
    if (window_thread) WaitForSingleObject(window_thread, INFINITE);
    HANDLE *handles[] = {&window_thread, &ready, &stopping};
    for (size_t i = 0; i < COUNT(handles); i++) {
        if (*handles[i]) CloseHandle(*handles[i]);
        *handles[i] = NULL;
    }
    desktop = (Desktop){0};
    queue.count = 0;
}

// ---------------------------------------------------------------- shortcuts

typedef struct { int id; UINT mods, virtual_key; DWORD error; } HotkeyJob;

static void register_job(void *arg) {
    HotkeyJob *j = arg;
    UnregisterHotKey(desktop.helper, j->id);
    j->error = j->virtual_key && !RegisterHotKey(desktop.helper, j->id, j->mods, j->virtual_key) ? GetLastError() : 0;
}

bool hotkey_register(int id, u8 mods, int key, Err *err) {
    enum { HOTKEY_ALT = 1, HOTKEY_SHIFT = 4 };                        // MOD_ALT and MOD_SHIFT of the Windows headers
    HotkeyJob j = {.id = id, .virtual_key = (UINT)key_to_virtual(key)};
    j.mods = (mods & SHORTCUT_REPEATS ? 0 : MOD_NOREPEAT) | (mods & MOD_CTRL ? MOD_CONTROL : 0) | (mods & MOD_ALT ? HOTKEY_ALT : 0) |
             (mods & MOD_SHIFT ? HOTKEY_SHIFT : 0) | (mods & MOD_SUPER ? MOD_WIN : 0);
    if (!j.virtual_key) return fail_shortcut(err, mods, key, "is not on this keyboard");
    run_on_window_thread(register_job, &j);
    if (j.error == ERROR_HOTKEY_ALREADY_REGISTERED) return fail_shortcut(err, mods, key, "is already used by another program");
    return !j.error || fail_shortcut(err, mods, key, "cannot be used as a shortcut");
}

void hotkey_unregister(int id) { run_on_window_thread(register_job, &(HotkeyJob){.id = id}); }

// ---------------------------------------------------------------- clipboard

// Another program may be using the clipboard right now, mostly for a few milliseconds.
static bool open_clipboard(void) {
    enum { TRIES = 20, PAUSE_MS = 10 };
    for (int i = 0; i < TRIES; i++, sleep_ms(PAUSE_MS)) if (OpenClipboard(desktop.helper)) return true;
    return false;
}

typedef struct { Arena *arena; char *text; } ClipboardGet;
static void get_job(void *arg) {
    ClipboardGet *j = arg;
    if (!open_clipboard()) return;
    HANDLE memory = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *text = memory ? GlobalLock(memory) : NULL;
    if (text) {
        j->text = utf8_from16n(j->arena, text, wcsnlen(text, GlobalSize(memory) / sizeof *text));
        char *to = j->text;
        for (const char *from = j->text; *from; from++) if (from[0] != '\r' || from[1] != '\n') *to++ = *from;
        *to = 0;
        GlobalUnlock(memory);
    }
    CloseClipboard();
}
char *clipboard_get(Arena *a) {
    ClipboardGet j = {.arena = a};
    run_on_window_thread(get_job, &j);
    return j.text;
}

static void set_job(void *arg) {
    const wchar_t *text = arg;
    size_t bytes = (wcslen(text) + 1) * sizeof *text;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void *to = memory ? GlobalLock(memory) : NULL;
    if (to) {
        memcpy(to, text, bytes);
        GlobalUnlock(memory);
    }
    bool given = false;                                               // the clipboard then owns the memory
    if (to && open_clipboard()) {
        EmptyClipboard();
        given = SetClipboardData(CF_UNICODETEXT, memory) != NULL;
        CloseClipboard();
    }
    if (memory && !given) GlobalFree(memory);
}
void clipboard_set(const char *text) {
    Arena a = {0};
    Buf lines = {.arena = &a};
    for (const char *c = text; *c; c++) {                             // other programs expect \r\n
        if (*c == '\n' && (c == text || c[-1] != '\r')) buf_putc(&lines, '\r');
        buf_putc(&lines, *c);
    }
    run_on_window_thread(set_job, utf16(&a, buf_str(&lines)));
    arena_release(&a);
}
