// What the Windows files of the desktop layer share.
//
// The window lives on a thread of its own. Windows keeps a thread to itself while the person drags or resizes a window or has a menu
// open, and this way the app goes on running and drawing meanwhile. That thread turns messages into events for the queue; the
// functions of window.h run on the main thread and use run_on_window_thread() for what only the owner of a window may do.
#pragma once
#include "desktop/desktop.h"
#include <windows.h>
#include <windowsx.h>
#undef MOD_ALT                                                        // window.h has its own, and MOD_ALT differs
#undef MOD_SHIFT

typedef struct {
    HINSTANCE program;
    HWND helper;                                                      // never shown: owns the tray icon, shortcuts and system news
    wchar_t class_name[64];
} Desktop;
extern Desktop desktop;

// desktop_windows.c
void push_event(Event e);                                             // from the window thread
void run_on_window_thread(void (*run)(void *), void *arg);            // returns when it has run
void run_with_com(void (*run)(void *), void *arg);                    // the same, for the shell's links: COM refuses to call other
                                                                      // programs while a thread answers a sent message
bool main_thread_waits(void);                                         // whether that is what the window thread is doing now
void wait_for_main_thread(HANDLE done, DWORD timeout_ms);             // still answers run_on_window_thread() meanwhile

// window_windows.c
struct Window {
    HWND hwnd;                                                        // NULL: no window is open
    int width, height;                                                // what the app was told
    float scale;
    bool show_when_drawn;                                             // it has not been shown yet
    // From here on for the window thread
    int min_width, min_height;                                        // points
    int client_width, client_height, dpi;                             // what the system says
    Rect maximize_button;
    HICON icon, small_icon;
    Arena picture;                                                    // what they are made from, again for each DPI
    const u32 *argb;                                                  // NULL: no icon was set
    int picture_width, picture_height;
};
extern struct Window the_window;                                      // there is one at a time
bool window_register_class(Err *err);
void window_apply_size(const Event *e);                               // when EV_RESIZE is handed out
void window_follow_theme(void);

// input_windows.c
bool input_message(HWND hwnd, UINT message, WPARAM w, LPARAM l, LRESULT *result);  // true when it was a key or the mouse
void input_begin_drag(HWND hwnd, WPARAM hit);                         // hands a drag to the system
int key_to_virtual(int key);                                          // 0 when no key types it

// tray_windows.c
HICON icon_from_picture(const u32 *argb, int width, int height, int size);  // NULL when it fails; free it with DestroyIcon
bool tray_message(UINT message, WPARAM w, LPARAM l);                  // true when it was about the tray icon

// dialog_windows.c
void dialog_closed(void);                                             // when EV_DIALOG is handed out
void dialog_cancel(void);                                             // the window that it belongs to goes
void links_stop(void);
