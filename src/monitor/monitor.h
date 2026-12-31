// One monitor: what it is, which settings it has, and reading and changing them. This is the only
// way to a monitor for the rest of the program. A Monitor belongs to one thread.
#pragma once
#include "capabilities.h"
#include "catalog.h"
#include "edit.h"
#include "reading.h"
#include "registers.h"
#include "rules.h"

typedef struct {
    // Set by monitor_open() and never changed. The texts live in `arena`.
    const char *id;
    // NULL when unknown.
    const char *connector;
    Model model;
    Edid edid;
    bool has_edid, is_asus;

    // May be set after opening. Keep the capabilities on disk, because reading them takes seconds;
    // and leave out the pauses, for tests.
    bool keep_caps, no_pauses;

    // For the functions below alone.
    Arena arena;
    Registers registers;
    // Learned when first needed: they cost messages.
    Layout layout;
    bool speaks_asus;
    const Setting *settings[SETTING_COUNT];
    bool caps_asked, has_caps;
    Caps caps;
    Err caps_error;
} Monitor;

void monitor_open(Monitor *m, const Display *d);
void monitor_close(Monitor *m);
// For the pauses that the bus needs, see DdcOptions. `monitor_pause` does not go by it.
void monitor_set_sleep_multiplier(Monitor *m, double multiplier);
void monitor_pause(const Monitor *m, u32 ms);

// ---- what it is

// NULL when the monitor gives none and none are known for its model.
const Caps *monitor_caps(Monitor *m, Err *err);
Layout monitor_layout(Monitor *m);

typedef struct {
    u16 version;
    // Of the controller that calibrates the panel. 0 when there is none, or it does not tell.
    u16 calibration;
} Firmware;
bool monitor_firmware(Monitor *m, Firmware *out, Err *err);

// ---- which settings it has

// NULL when there is no such setting for this kind of monitor.
const Setting *monitor_setting(Monitor *m, SettingId id);
// Why this very monitor does not have it.
typedef enum {
    LACK_NOTHING,
    LACK_NOT_ASUS,
    LACK_NOT_ON_OLED,
    LACK_CODE,
    LACK_SWITCH,
    LACK_VALUE,
    LACK_MARKED,
} Lack;
Lack monitor_lack(Monitor *m, const Setting *s);
enum { LACK_TEXT = 64 };
void lack_text(Lack lack, const Setting *s, char out[LACK_TEXT]);
// NULL unless this very monitor has it.
const Setting *monitor_supported(Monitor *m, SettingId id);
// One bit for each choice to offer: those this monitor lists, or all when it lists none of them.
void monitor_offered(Monitor *m, const Setting *s, u64 out[2]);

// ---- reading

// Settings that share a code, or depend on the same other one, are read with one message until a
// new round begins.
bool monitor_read(Monitor *m, const Setting *s, Reading *out, Err *err);
void monitor_new_round(Monitor *m);
// Nothing that was asked for in this round got an answer.
bool monitor_is_silent(const Monitor *m);
// Without asking: the value as it was last read or written, if nothing since may have changed it.
bool monitor_known(const Monitor *m, const Setting *s, u16 *value);
// The monitor's menu counts this setting in steps that stand for something else, so only an answer
// of the monitor tells how to show a new value.
bool monitor_has_own_steps(Monitor *m, const Setting *s);
// One code as it is. The first always asks, the second at most once a round.
bool monitor_read_code(Monitor *m, u8 code, Vcp *out, Err *err);
bool monitor_look_at_code(Monitor *m, u8 code, Vcp *out, Err *err);
// The same as the first, with UNREADABLE for no answer.
i32 monitor_value_of_code(Monitor *m, u8 code);
// The charge of its battery in percent, UNREADABLE without one.
i32 monitor_battery(Monitor *m);
// It says that its screen is off. A monitor that says nothing may only be busy.
bool monitor_is_off(Monitor *m);

// ---- changing. `effect` tells what else the monitor will have changed; NULL if nobody asks

bool monitor_edit(Monitor *m, Edit edit, Effect *effect, Err *err);
// Bits of VCP_SWITCHES, in a single write.
bool monitor_write_switches(Monitor *m, u16 on, u16 off, Effect *effect, Err *err);
// One code as it is.
bool monitor_write_code(Monitor *m, u8 code, u16 value, Effect *effect, Err *err);
// The code of the picture mode, with the step in between that some modes need.
bool monitor_write_mode(Monitor *m, u16 value, Effect *effect, Err *err);
