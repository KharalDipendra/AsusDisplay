#include "idle.h"
#include <windows.h>

// Windows answers without anything to keep open.
struct IdleWatch {
    char nothing;
};

IdleWatch *idle_watch_start(Arena *a) {
    return NEW(a, IdleWatch);
}
void idle_watch_stop(UNUSED IdleWatch *watch) {}

bool idle_time_ms(UNUSED IdleWatch *watch, u64 *out) {
    LASTINPUTINFO last = {.cbSize = sizeof last};
    if (!GetLastInputInfo(&last)) return false;
    // Both times wrap around after 49 days, and so does the difference.
    *out = GetTickCount() - last.dwTime;
    return true;
}
