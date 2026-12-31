// Battery care for portable ZenScreen monitors.
#pragma once
#include "base/json.h"

typedef struct {
    bool battery_mode, optimized_charging, balanced_laptop_battery, stop_pd_out, auto_dim,
        reduce_refresh_on_battery;
    u8 battery_threshold, stop_pd_out_threshold;
} ZenConfig;
ZenConfig zen_config_load(void);
bool zen_config_save(const ZenConfig *c, Err *err);

typedef struct {
    bool on_ac, has_battery;
    u8 percent;
} HostPower;
HostPower host_power(void);

typedef struct {
    bool ok;
    u16 v;
} OptU16;
#define SOME_U16(x) ((OptU16){true, (u16)(x)})
// What was changed on a monitor's behalf, so it can be put back.
typedef struct {
    bool battery_mode_active, charging_paused, pd_out_stopped, dimmed;
    OptU16 saved_brightness, saved_pd_in;
} ZenState;
typedef enum { ZEN_BRIGHTNESS, ZEN_PD_IN, ZEN_PD_OUT } ZenWhat;
typedef struct {
    ZenWhat what;
    u16 value;
} ZenAction;
enum { ZEN_MAX_ACTIONS = 8 };

size_t zen_battery_step(const ZenConfig *c, ZenState *s, OptU16 battery, OptU16 pd_in,
                        const u16 *pd_in_values, size_t pd_in_count, OptU16 brightness,
                        HostPower host, ZenAction out[ZEN_MAX_ACTIONS]);
