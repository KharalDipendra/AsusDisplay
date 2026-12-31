// Everything that exists once per program on Windows, and how the main thread and the window
// thread reach each other. window_thread.c explains the arrangement.
#pragma once
#include "app_window.h"
#include "base/arena.h"
#include "base/error.h"
#include "base/thread.h"
#include "desktop/desktop.h"
#include "desktop/overlay.h"

// ---- what each file keeps

// events.c: what the window thread has to tell the app.
typedef struct {
    Mutex lock; // for the other three
    Cond news;
    EventQueue queue;
    bool woken; // desktop_wake() was called and the app does not know yet
} Mailbox;

// window_thread.c
typedef struct {
    Thread thread;
    HWND helper;       // never shown: hears about jobs, shortcuts, the tray icon and the system
    int jobs_running;  // the main thread waits for these. The window thread's
    HANDLE size_drawn; // set by the main thread: the window shows a picture of its newest size
    HANDLE app_ended;  // set by the main thread: nothing more is to come from the app
} WindowThread;

// system_news.c
typedef struct {
    atomic_bool dark;
    bool asleep; // the window thread's
} SystemNews;

// tray.c and tray_menu.c, on the window thread
typedef struct {
    Arena arena;
    TrayItem *items;
    size_t count;
    wchar_t tooltip[128];
    HICON icon;
    bool wanted; // the app shows a tray icon
    bool added;  // the taskbar has our icon
    bool menu_open;
    UINT taskbar_created; // the message that there is a new taskbar
} Tray;

// file_dialog.c. The main thread's, but while a dialog is open the arena and the path belong to
// the thread that runs it.
typedef struct {
    bool open; // until EV_DIALOG has been handed out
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
    wchar_t name[64]; // of the app, and of the class of its window
    Mailbox mailbox;
    WindowThread window_thread;
    SystemNews news;
    // There is one window at a time. Its memory stays when it is closed, because the window thread
    // may then still be in the middle of one of its messages.
    Window window;
    Tray tray;
    FileDialog dialog;
    Overlays overlays;
    bool com_started; // links.c, on the window thread
} Desktop;
extern Desktop desktop;

// ---- from the window thread to the app

void push_event(DesktopEvent e); // events.c. Never waits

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
bool main_thread_waits(void); // for a job of ours, so there is no point in waiting for it

// ---- for messages of the helper window, on the window thread

bool news_message(const MSG *m, LRESULT *answer);
void news_read_theme(void); // before the window thread starts
void tray_start(void);      // before the helper window can get a message
bool tray_message(const MSG *m);
void tray_open_menu(int x, int y);
void links_stop(void);

// ---- on the main thread

void dialog_handed_out(void); // EV_DIALOG
void dialog_cancel(void);     // the window it belongs to goes
