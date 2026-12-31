// Tells double clicks from single ones, which neither X11 nor Wayland does.
#include "desktop_linux.h"
#include "base/types.h"
#include <stdlib.h>

int count_clicks(int button, int x, int y, u32 time) {
    enum { REACH = 5 }; // points
    typeof(desktop.last_press) *last = &desktop.last_press;
    int reach = (int)(REACH * desktop.window.scale);
    bool soon = time - last->time <= (u32)desktop.settings.double_click_ms;
    bool near = abs(x - last->x) <= reach && abs(y - last->y) <= reach;
    bool again = button == last->button && soon && near;
    *last = (typeof(*last)){
        .button = button, .x = x, .y = y, .clicks = again ? last->clicks + 1 : 1, .time = time};
    return last->clicks;
}
