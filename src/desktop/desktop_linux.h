// What the Linux files of the desktop share: the window as the app knows it, the state of the loop,
// and the calls between the two.
//
//   desktop_linux.c    start-up and the loop that waits for everything at once
//   display_linux.c    chooses between X11 and Wayland, for every call that depends on it
//   shared_memory_linux.c    memory that the display server reads directly
//   x11/, wayland/     one folder for each display protocol; its backend.h is what display_linux.c
//                      calls
//   dbus/              the session's other services: tray, links, file dialogs, dark mode
#pragma once
#include "desktop.h"
#include "base/error.h"
#include <signal.h>
#include <stdatomic.h>

// ---- state

// display_linux.c opens and closes it. In between x11/ or wayland/ keeps it up to date.
typedef struct {
    bool open;
    char title[128];
    // What the app asked for, in points.
    int want_width, want_height, min_width, min_height;
    // What the app was told last, in pixels.
    int width, height;
    float scale;
    bool maximized, focused;
    Cursor cursor;
} Window;

static inline int to_pixels(int points, float scale) {
    return (int)((float)points * scale + 0.5f);
}

// What the person set for the whole desktop. Under X11 it comes from the server; Wayland only has
// the cursor.
typedef struct {
    float scale;
    int cursor_size, double_click_ms;
    char cursor_theme[64];
    bool subpixel;
    // The name of the toolkit's theme says so.
    bool dark;
} DesktopSettings;

typedef enum { DISPLAY_NONE, DISPLAY_X11, DISPLAY_WAYLAND } DisplayKind;

typedef struct {
    DisplayKind display;
    char app_id[64];
    // There is one at a time.
    Window window;
    EventQueue events;
    DesktopSettings settings;
    // Whoever was clicked on, a menu or the tray, lets our window come to the front with this.
    char activation_token[256];
    // X11: which launch from a menu our window is the answer to.
    char startup_id[256];
    // For double clicks.
    struct {
        int button, x, y, clicks;
        u32 time;
    } last_press;
    // Under Wayland, when the X server that takes our shortcuts has ended: when to look whether
    // there is one again, and how long to wait after that. 0: not planned yet.
    struct {
        u64 due, started;
        int pause_ms;
    } x11_again;
    // An eventfd that makes the loop's poll() return. Other threads may want to wake us before it
    // is there.
    int wake_fd;
    atomic_bool can_wake;
    // desktop_wake() was called and nobody has been told yet.
    bool woken;
    // By a signal, which can come at any time.
    volatile sig_atomic_t asked_to_quit;
} Desktop;
extern Desktop desktop;

// ---- desktop_linux.c

void push_event(DesktopEvent e);
bool event_waiting(DesktopEventKind kind);

// ---- clicks_linux.c

// For a press: 2 when it makes a double click. `time` is in milliseconds.
int count_clicks(int button, int x, int y, u32 time);

// ---- shared_memory_linux.c

// The descriptor by which another program gets at `memory` too, -1 on failure. It is the caller's
// to close, and `memory` to unmap.
int shared_memory_make(size_t bytes, void **memory);

// ---- display_linux.c, for the loop

// Wayland if there is one, else X11.
bool display_start(Err *err);
void display_stop(void);
// The display server hung up.
bool display_gone(void);
// Sends what is waiting to be sent.
void display_flush(void);
// Handles what has arrived. False when that was nothing.
bool display_handle_events(void);
// What to poll for reading; -1 where there is nothing to poll.
enum { DISPLAY_SOCKETS = 2 };
void display_sockets(int fds[DISPLAY_SOCKETS]);
// Milliseconds until display_run_timers() has something to do, -1 when it has nothing.
int display_next_timer(void);
// Under Wayland: repeats a key that is held down, and looks for an X server that has ended.
void display_run_timers(void);
// When EV_RESIZE is handed to the app.
void display_apply_size(int width, int height);

// A step of a mouse wheel, in lines.
enum { LINES_PER_STEP = 3 };
