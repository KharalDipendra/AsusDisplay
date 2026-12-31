// A change to one setting, as plain data: what the tool was asked for, what a control in the window
// was moved to, what a hotkey does.
#pragma once
#include "setting.h"
#include "base/error.h"

typedef enum { EDIT_SET, EDIT_STEP, EDIT_FLIP } EditKind;
typedef struct {
    SettingId id;
    EditKind kind;
    // The value to set, or how far to step.
    i32 amount;
    // Do it although it is disruptive, or although the monitor does not list the value.
    bool force;
} Edit;

// "40", "+5", "0x0F", "racing", "on", "toggle": whatever fits the kind of setting.
bool edit_parse(const Setting *s, const char *text, bool force, Edit *out, Err *err);
// Some settings are only to be read, and some need `force`.
bool edit_is_allowed(const Setting *s, bool force, Err *err);
// Where a slider ends up that stands at `now` and goes up to `max`.
bool edit_slider_value(Edit edit, u16 now, u16 max, u16 *out, Err *err);
