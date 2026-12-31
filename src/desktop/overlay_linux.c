// The numbers on the screens and the veil over inactive windows exist on Windows only.
#include "overlay.h"

void overlay_identify(Rect screen, int number, BadgeColors colors) {
    (void)screen, (void)number, (void)colors;
}

void overlay_target_mode(const Rect *screen) {
    (void)screen;
}
