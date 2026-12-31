// The window thread, and how it and the main thread work together.
//
// Windows sends the messages of a window to the thread that created it, and keeps that thread to
// itself while a person drags or resizes the window or has a menu open. So everything that receives
// messages is created on a thread of its own, and the app on the main thread goes on running and
// drawing meanwhile.
//
//   window thread   owns the window, the tray icon and its menu, the shortcuts, the overlays, and a
//                   helper window that hears what the system has to say
//   main thread     owns the app, the pixels it draws and what it has been told so far
//
// This is all that crosses over:
//
//   events     to main      push_event() puts them into a queue and never waits.
//   jobs       to window    run_on_window_thread(): what only the owner of a window may do. The
//                           main thread waits until the job is done.
//   requests   to window    PostMessage(): what takes as long as a person or an animation does, so
//                           a drag, minimising and maximising. Nobody waits.
//   shared     both ways    the members of Window marked "for both", under their locks.
//   signals    to window    `size_drawn` and `app_ended`. The window thread waits for these in
//                           wait_for_main_thread(), for a limited time.
//
// They cannot lock each other up: a window thread that waits still does jobs, and it does not wait
// for a picture while the main thread waits for a job.
#include "windows_desktop.h"
#include "base/clock.h"
#include "base/error.h"
#include "base/thread.h"

// What the main thread sends to the helper window.
enum { WM_RUN_JOB = WM_APP + 1, WM_LEAVE };

typedef struct {
    void (*run)(void *);
    void *job;
    // NULL for one that was sent: its sender goes on when the message is answered.
    HANDLE done;
} Job;

// ---- on the main thread

void run_on_window_thread(void (*run)(void *), void *job) {
    const Job j = {.run = run, .job = job};
    if (desktop.window_thread.helper)
        SendMessageW(desktop.window_thread.helper, WM_RUN_JOB, 0, (LPARAM)&j);
}

void run_posted_on_window_thread(void (*run)(void *), void *job) {
    const Job j = {.run = run, .job = job, .done = CreateEventW(NULL, FALSE, FALSE, NULL)};
    HWND helper = desktop.window_thread.helper;
    if (!j.done) return;
    if (helper && PostMessageW(helper, WM_RUN_JOB, 0, (LPARAM)&j))
        WaitForSingleObject(j.done, INFINITE);
    CloseHandle(j.done);
}

// ---- on the window thread

static void run_job(const Job *j) {
    HANDLE done = j->done; // the job is gone as soon as the main thread goes on
    desktop.window_thread.jobs_running++;
    j->run(j->job);
    desktop.window_thread.jobs_running--;
    if (done) SetEvent(done);
}

bool main_thread_waits(void) {
    return desktop.window_thread.jobs_running > 0;
}

void wait_for_main_thread(HANDLE done, DWORD timeout_ms) {
    enum { A_JOB_WAITS = WAIT_OBJECT_0 + 1 };
    u64 end = now_ms() + timeout_ms;
    for (u64 now; (now = now_ms()) < end;) {
        DWORD why = MsgWaitForMultipleObjects(1, &done, FALSE, (DWORD)(end - now), QS_SENDMESSAGE);
        if (why != A_JOB_WAITS) return;
        MSG m;
        PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE); // runs what was sent to us
    }
}

static LRESULT CALLBACK helper_procedure(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    const MSG m = {.hwnd = hwnd, .message = message, .wParam = wparam, .lParam = lparam};
    LRESULT answer = 0;
    if (tray_message(&m) || news_message(&m, &answer)) return answer;
    switch (message) {
    case WM_RUN_JOB: run_job((const Job *)lparam); return 0;
    case WM_LEAVE:
        DestroyWindow(hwnd);
        PostQuitMessage(0);
        return 0;
    default: return DefWindowProcW(hwnd, message, wparam, lparam);
    }
}

// Not a message-only window: those do not hear about the taskbar, displays or the end of the
// session.
static HWND create_helper(void) {
    static const wchar_t CLASS[] = L"AsusDisplayHelper";
    RegisterClassExW(&(WNDCLASSEXW){.cbSize = sizeof(WNDCLASSEXW),
                                    .lpfnWndProc = helper_procedure,
                                    .hInstance = desktop.program,
                                    .lpszClassName = CLASS});
    return CreateWindowExW(WS_EX_TOOLWINDOW, CLASS, L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL,
                           desktop.program, NULL);
}

static void window_thread_main(void *ready) {
    tray_start();
    HWND helper = desktop.window_thread.helper = create_helper();
    SetEvent(ready);
    if (!helper) return;
    HPOWERNOTIFY power = RegisterSuspendResumeNotification(helper, DEVICE_NOTIFY_WINDOW_HANDLE);
    for (MSG m; GetMessageW(&m, NULL, 0, 0) > 0;) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (power) UnregisterSuspendResumeNotification(power);
    links_stop();
}

// ---- start and stop, on the main thread

bool window_thread_start(Err *err) {
    WindowThread *t = &desktop.window_thread;
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    t->size_drawn = CreateEventW(NULL, FALSE, FALSE, NULL);
    t->app_ended = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (ready && t->size_drawn && t->app_ended
        && thread_start(&t->thread, window_thread_main, ready))
        WaitForSingleObject(ready, INFINITE);
    if (ready) CloseHandle(ready);
    if (t->helper) return true;
    window_thread_stop();
    return fail(err, "Cannot start the window thread");
}

void window_thread_stop(void) {
    WindowThread *t = &desktop.window_thread;
    if (t->app_ended) SetEvent(t->app_ended);
    if (t->helper) PostMessageW(t->helper, WM_LEAVE, 0, 0);
    if (t->thread) thread_join(t->thread);
    if (t->size_drawn) CloseHandle(t->size_drawn);
    if (t->app_ended) CloseHandle(t->app_ended);
    *t = (WindowThread){0};
}
