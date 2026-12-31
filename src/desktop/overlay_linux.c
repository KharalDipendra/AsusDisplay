// The numbers on the screens and the veil over inactive windows exist on Windows only.
#include "service/worker.h"

void overlay_identify(const OsDisplay *displays, size_t count) {
    (void)displays, (void)count;
}
void overlay_target_mode(const ScreenRect *area) {
    (void)area;
}
