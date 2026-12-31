#include "battery_options.h"
#include "base/config.h"
#include "base/fields.h"

static const char FILE_NAME[] = "zenscreen.json";

BatteryOptions battery_options_load(void) {
    enum { USUAL = DEFAULT_BATTERY_THRESHOLD };
    Arena t = {0};
    Fields f = fields_of(load_json(&t, FILE_NAME));
    BatteryOptions o = {
        .dim_when_low = field_bool_or(&f, "battery_mode", false),
        .dim_threshold = (u8)field_int_or(&f, "battery_threshold", 0, UINT8_MAX, USUAL),
        .pause_when_full = field_bool_or(&f, "optimized_charging", false),
        .spare_laptop = field_bool_or(&f, "balanced_laptop_battery", false),
        .stop_power_out = field_bool_or(&f, "stop_pd_out", false),
        .power_out_threshold = (u8)field_int_or(&f, "stop_pd_out_threshold", 0, UINT8_MAX, USUAL),
        .auto_dim = field_bool_or(&f, "auto_dim", false),
        .reduce_refresh = field_bool_or(&f, "reduce_refresh_on_battery", false),
    };
    arena_release(&t);
    if (f.ok) return o;
    return (BatteryOptions){.dim_threshold = USUAL, .power_out_threshold = USUAL};
}

bool battery_options_save(const BatteryOptions *o, Err *err) {
    Arena t = {0};
    Json *j = json_object(&t);
    json_set(j, "battery_mode", json_new_bool(&t, o->dim_when_low));
    json_set(j, "battery_threshold", json_new_int(&t, o->dim_threshold));
    json_set(j, "optimized_charging", json_new_bool(&t, o->pause_when_full));
    json_set(j, "balanced_laptop_battery", json_new_bool(&t, o->spare_laptop));
    json_set(j, "stop_pd_out", json_new_bool(&t, o->stop_power_out));
    json_set(j, "stop_pd_out_threshold", json_new_int(&t, o->power_out_threshold));
    json_set(j, "auto_dim", json_new_bool(&t, o->auto_dim));
    json_set(j, "reduce_refresh_on_battery", json_new_bool(&t, o->reduce_refresh));
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}
