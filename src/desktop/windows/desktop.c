// Start and stop of the desktop part, and its one piece of state.
#include "windows_desktop.h"
#include "base/error.h"

Desktop desktop;

bool desktop_start(const char *app_id, Err *err) {
    // Fails when the program's manifest says so already.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    desktop.program = GetModuleHandleW(NULL);
    MultiByteToWideChar(CP_UTF8, 0, app_id, -1, desktop.name, COUNT(desktop.name) - 1);
    news_read_theme();
    return window_register_class(err) && window_thread_start(err);
}

// The lock of the mailbox stays as it is: other threads may still call desktop_wake().
void desktop_stop(void) {
    window_thread_stop();
    desktop.mailbox.queue.count = 0;
}
