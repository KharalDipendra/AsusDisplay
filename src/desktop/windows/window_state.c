// How large the window is and whether it is shown, maximised or in use. Windows decides about all
// of it, and the app is told with an event.
#include "windows_desktop.h"
#include "base/thread.h"

// ---- size, on the window thread

// False when the app has nothing new to draw.
static bool note_size(Window *w) {
    RECT client;
    GetClientRect(w->hwnd, &client);
    if (IsIconic(w->hwnd) || client.right <= 0 || client.bottom <= 0) return false;
    int dpi = (int)GetDpiForWindow(w->hwnd);
    mutex_lock(&w->lock);
    bool changed = client.right != w->client_width || client.bottom != w->client_height
                   || dpi != w->dpi;
    w->client_width = client.right;
    w->client_height = client.bottom;
    mutex_unlock(&w->lock);
    w->dpi = dpi;
    return changed;
}

// The screen shows the new size as soon as the message about it is answered, so the app gets a
// moment to draw it before that. This keeps the edges from trembling while one resizes the window.
void window_size_changed(Window *w) {
    enum { PATIENCE_MS = 100 };
    if (!note_size(w)) return;
    ResetEvent(desktop.window_thread.size_drawn);
    push_event((DesktopEvent){.kind = EV_RESIZE,
                              .resize = {w->client_width, w->client_height, scale_of(w->dpi)}});
    if (IsWindowVisible(w->hwnd) && !main_thread_waits())
        wait_for_main_thread(desktop.window_thread.size_drawn, PATIENCE_MS);
}

// ---- shown, maximised, in use, on the window thread

void window_state_changed(Window *w) {
    mutex_lock(&w->lock);
    WindowState before = w->state, *now = &w->state;
    now->visible = IsWindowVisible(w->hwnd);
    now->minimized = IsIconic(w->hwnd);
    if (!now->minimized) now->maximized = IsZoomed(w->hwnd);
    bool changed = before.visible != now->visible || before.minimized != now->minimized
                   || before.maximized != now->maximized;
    mutex_unlock(&w->lock);
    if (changed) push_event((DesktopEvent){.kind = EV_STATE});
}

void window_focus_changed(Window *w, bool focused) {
    mutex_lock(&w->lock);
    w->state.focused = focused;
    mutex_unlock(&w->lock);
    push_event((DesktopEvent){.kind = focused ? EV_FOCUS : EV_BLUR});
}

// ---- what the app is told, on the main thread

void window_take_size(Window *w, int width, int height, float scale) {
    if (!w->hwnd) return; // closed in the meantime
    w->width = width;
    w->height = height;
    w->scale = scale;
    picture_fit(&w->picture, width, height);
}

float window_scale(const Window *w) {
    return w->scale;
}

void window_size(const Window *w, int *width, int *height) {
    *width = w->width;
    *height = w->height;
}

WindowState window_state(const Window *w) {
    Mutex *lock = (Mutex *)&w->lock; // taking it doesn't change the window
    mutex_lock(lock);
    WindowState now = w->state;
    mutex_unlock(lock);
    return now;
}
