// Carrying out a change: write it, wait as the rules say, read back what it changed, copy it to
// monitors of the same model and tell the app. Everything that changes a setting comes through
// here: the app, shortcuts, the schedule, rules for programs and the command-line tool.
#pragma once
#include "desk.h"

// A change that failed is told once: what goes on trying it later says that it is a retry.
typedef enum { FIRST_TRY, RETRY } Attempt;

// What is there afterwards is what "Revert" goes back to. False, with a message for the user, when
// the monitor did not take it.
bool change_carry_out(Desk *d, MonitorHandle handle, Edit edit, Attempt attempt);
// The same without the monitors of the same model, for those who name every monitor themselves.
bool change_carry_out_alone(Desk *d, MonitorHandle handle, Edit edit, Attempt attempt);
// The same for a request from the app, which hears EVENT_EDIT_DONE at the end. Takes the switches
// that wait behind it along when they fit in one write.
void change_carry_out_request(Desk *d, const Request *r);
// `keep`: as after change_carry_out(), otherwise "Revert" goes back to what was there before.
bool change_apply_profile(Desk *d, MonitorHandle handle, const char *name, bool keep,
                          Attempt attempt);
// Reads what a change made different and nobody has read yet, because something newer waited then.
// One monitor at a time; false when there is nothing left.
bool change_read_rest(Desk *d);
// The command-line tool has written to this monitor: reads back what `effect` says and keeps it.
// Monitors of the same model are left alone, since the tool names those it means. SETTING_NONE when
// it was a whole profile.
void change_follow_up(Desk *d, MonitorHandle handle, SettingId id, const Effect *effect);
