// Everything that exists once per program on Windows, and how the main thread and the window
// thread reach each other. window_thread.c explains the arrangement.
#pragma once
#include "app_window.h"
#include "base/arena.h"
#include "base/error.h"
#include "base/thread.h"
#include "desktop/desktop.h"
#include "desktop/file_dialog.h"
#include "desktop/overlay.h"

// ---- what each file keeps

// events.c: what the window thread has to tell the app.
typedef struct {
    // For the other three.
    Mutex lock;
    Cond news;
    EventQueue queue;
    // desktop_wake() was called and the app does not know yet.
    bool woken;
} Mailbox;

// window_thread.c
typedef struct {
    Thread thread;
    // Never shown: hears about jobs, shortcuts, the tray icon and the system.
    HWND helper;
    // The main thread waits for these. The window thread's.
    int jobs_running;
    // Set by the main thread: the window shows a picture of its newest size.
    HANDLE size_drawn;
    // Set by the main thread: nothing more is to come from the app.
    HANDLE app_ended;
} WindowThread;

// system_news.c
typedef struct {
    atomic_bool dark;
    // The window thread's.
    bool asleep;
} SystemNews;

// tray.c and tray_menu.c, on the window thread
typedef struct {
    Arena arena;
    TrayItem *items;
    size_t count;
    wchar_t tooltip[128];
    HICON icon;
    // What the icon was made from.
    u32 *picture;
    int picture_size;
    // The app shows a tray icon.
    bool wanted;
    // The taskbar has our icon.
    bool added;
    bool menu_open;
    // The message that there is a new taskbar.
    UINT taskbar_created;
} Tray;

// file_dialog.c. The main thread's, but while a dialog is open the arena and the path belong to
// the thread that runs it.
typedef struct {
    // Until EV_DIALOG has been handed out.
    bool open;
    Arena arena;
    DialogOptions options;
    HWND owner;
    DWORD thread;
    const char *path;
} FileDialog;

// overlay.c, on the window thread
typedef struct {
    BadgeColors badge_colors;
    HWND veil;
    HWINEVENTHOOK veil_hook;
    Rect veil_area;
} Overlays;

// Each member is changed only by the file it belongs to.
typedef struct {
    HINSTANCE program;
    // Of the app, and of the class of its window.
    wchar_t name[64];
    Mailbox mailbox;
    WindowThread window_thread;
    SystemNews news;
    // There is one window at a time. Its memory stays when it is closed, because the window thread
    // may then still be in the middle of one of its messages.
    Window window;
    Tray tray;
    FileDialog dialog;
    Overlays overlays;
    // links.c, on the window thread.
    bool com_started;
} Desktop;
extern Desktop desktop;

// ---- from the window thread to the app

// events.c. Never waits.
void push_event(DesktopEvent e);

// ---- from the main thread to the window thread

bool window_thread_start(Err *err);
void window_thread_stop(void);

// Runs a function there and returns when it is done. `job` may point to the caller's variables.
void run_on_window_thread(void (*run)(void *), void *job);
// The same for what starts COM: that refuses to call other programs while a thread answers a sent
// message, so this one is posted.
void run_posted_on_window_thread(void (*run)(void *), void *job);

// On the window thread: gives the main thread time to set `done`, and does its jobs meanwhile.
void wait_for_main_thread(HANDLE done, DWORD timeout_ms);
// For a job of ours, so there is no point in waiting for it.
bool main_thread_waits(void);

// ---- for messages of the helper window, on the window thread

bool news_message(const MSG *m, LRESULT *answer);
// Before the window thread starts.
void news_read_theme(void);
// Before the helper window can get a message.
void tray_start(void);
bool tray_message(const MSG *m);
void tray_open_menu(int x, int y);
void links_stop(void);

// ---- on the main thread

// The app has taken EV_DIALOG.
void dialog_handed_out(void);
// The window it belongs to goes.
void dialog_cancel(void);
