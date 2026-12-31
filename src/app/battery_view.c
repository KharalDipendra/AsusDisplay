#include "battery_view.h"

void battery_take(BatteryView *v, const Event *e) {
    if (e->answers >= v->request) v->options = e->battery_options;
}

void battery_set(BatteryView *v, const BatteryOptions *options) {
    v->options = *options;
    v->request = request_send(
        (Request){.kind = REQUEST_BATTERY_OPTIONS, .battery_options = *options});
}
