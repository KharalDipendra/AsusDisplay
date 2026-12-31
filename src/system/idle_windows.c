#include "base/types.h"
#include "service/worker.h"
#include <windows.h>

bool idle_time_ms(u64 *out) {
    LASTINPUTINFO last = {.cbSize = sizeof last};
    if (!GetLastInputInfo(&last)) return false;
    *out = GetTickCount()
           - last.dwTime; // both wrap around after 49 days, and so does the difference
    return true;
}
void idle_end(void) {}
