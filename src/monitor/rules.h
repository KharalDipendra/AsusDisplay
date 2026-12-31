// What ASUS monitors do by themselves when a value is written, and which values must not be written
// back. Everything here is a fact about the hardware; the code that follows from it is elsewhere.
#pragma once
#include "catalog.h"
#include "bus/protocol.h"

enum {
    // After another picture mode, until the monitor has loaded that mode's own values.
    MODE_CHANGE_MS = 1000,
    // Between choosing one of the two HLG groups of a ProArt and its preset.
    HLG_GROUP_MS = 100,
    // After the blue light filter, until brightness and blue gain have moved with it.
    BLUE_LIGHT_MS = 150,
};

typedef enum {
    // Nothing but the value itself.
    REACH_ITSELF,
    // The codes of the effect too.
    REACH_CODES,
    // The whole picture: every mode has its own values.
    REACH_PICTURE,
    REACH_EVERYTHING,
} Reach;

typedef struct {
    Reach reach;
    CodeSet codes;
    // Codes that may have changed as well. Worth reading again, but not writing again.
    CodeSet doubtful;
    // The monitor misses a message that comes sooner.
    u16 rest_ms;
    // Until what it changed can be read.
    u16 settle_ms;
    // It takes a while until the monitor reports the new value. Until then the others are old too.
    bool reports_late;
} Effect;

// `was` is the value before; the opposite of `value` when it is not known.
Effect rules_effect(Layout layout, ProductLine line, u8 code, u16 was, u16 value);
bool effect_touches(const Effect *e, const Setting *s);

// ---- for those who have a request at hand and no monitor yet

// Writing it makes the monitor do something each time, so the last of several does not stand for
// all of them.
bool rules_is_command(SettingId id);
// Each of its values brings its own values for other settings, so nothing written before it may be
// written after it instead, or the other way round.
bool rules_brings_values(SettingId id);
// Much of the picture is different afterwards: there is no use in going on to read the old one.
bool rules_outdates_picture(SettingId id);

// ---- facts

// The code of the picture mode.
u8 rules_mode_code(ProductLine line);
// The two HDR HLG presets of a ProArt can only be reached from their group, which has the same high
// byte and 00 in the low one.
bool rules_is_hlg_preset(ProductLine line, u8 code, u16 value);

// Whether a monitor that lists `values` for the code of a choice takes `raw`.
bool rules_lists_choice(const Setting *s, ProductLine line, u16 raw, const u16 *values,
                        size_t count);

// The monitor takes this switch and may then leave it off all the same. This is what it needs, for
// the user; NULL for every other setting.
const char *rules_refusal(SettingId id);

// Must not be written by undo, compare or a profile: factory resets, power, keys of the menu and
// the like. `settings` are those the monitor has.
bool rules_is_off_limits(Layout layout, const Setting *const settings[SETTING_COUNT], u8 code);

// With one of its first two crosshairs on, the XG27UQ gives a limit of 3722 x 2042, but its own
// menu goes to 3774 x 2094. This is what is missing. (Issue #11. The limit of the Target Points is
// right; that of the others has not been measured.)
u16 rules_crosshair_extra(const Model *model, u16 crosshair);

// The number the monitor's own menu shows for step 1.
u16 rules_menu_step(const Setting *s, Layout layout, ProductLine line, u16 max);

// Has a stand in which the screen turns, and says in VCP_ORIENTATION how it stands.
bool rules_can_be_turned(const Model *model);
bool rules_may_have_battery(const Model *model);
// `power` is the value of VCP_POWER.
bool rules_is_off(u16 power);
// `raw` is the value of VCP_BATTERY. Monitors without a battery give one as well.
bool rules_is_charge(u16 raw);

// Whether `modes`, the values listed for the picture mode, are those of the DisplayWidget layout.
bool rules_are_displaywidget_modes(const u16 *modes, size_t count);
// The vendor byte that ASUS monitors give under VCP_VERSION.
bool rules_is_asus_vendor(u16 vendor);
