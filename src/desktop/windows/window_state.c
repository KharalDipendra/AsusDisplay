// How large the window is and whether it is maximised. Windows decides about both, and the app is
// told with an event.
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

// ---- maximised, on the window thread

void window_state_changed(Window *w) {
    if (IsIconic(w->hwnd)) return; // it comes back the way it was
    bool maximized = IsZoomed(w->hwnd);
    if (atomic_exchange(&w->maximized, maximized) == maximized) return;
    push_event((DesktopEvent){.kind = EV_STATE});
}

// ---- what the app is told, on the main thread

void window_take_size(Window *w, int width, int height, float scale) {
    if (!w->hwnd) return; // closed in the meantime
    w->width = width;
    w->height = height;
    w->scale = scale;
    picture_fit(&w->picture, width, height);
}

float window_scale(void) {
    return desktop.window.scale;
}

void window_size(int *width, int *height) {
    *width = desktop.window.width;
    *height = desktop.window.height;
}

bool window_is_maximized(void) {
    return atomic_load(&desktop.window.maximized);
}
