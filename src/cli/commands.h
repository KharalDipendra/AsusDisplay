// The functions that carry out the commands, by the file they are in. Each takes its own member of
// the union in `c`, prints its result, as text or as JSON, and returns false with the reason in
// `err` when it fails.
#pragma once
#include "command.h"

// ---- on each selected monitor (monitors.c)

// Does something with one monitor. It prints its text itself, but only without --json. What --json
// prints goes into `result`, because the results of all monitors make one document.
typedef bool OnMonitor(Arena *a, Monitor *m, const Command *c, Json **result, Err *err);
// The first failure ends it.
bool on_monitors(Arena *a, const Command *c, OnMonitor *act, Err *err);
// All that are plugged in, for monitors_close(). NULL when there are none, which is an error.
Monitor *open_monitors(Arena *a, const Command *c, size_t *count, Err *err);

// ask.c
bool ask(Arena *a, const Command *c, Err *err);

// settings.c
OnMonitor show_features, show_missing, show_capabilities, read_or_write_code;

// reports.c
OnMonitor show_report, check_firmware, show_color_report;

// ---- saved profiles (profiles.c)

OnMonitor save_profile;
bool list_profiles(Arena *a, const Command *c, Err *err);
bool delete_profile(Arena *a, const Command *c, Err *err);
bool export_profile(Arena *a, const Command *c, Err *err);
bool import_profile(Arena *a, const Command *c, Err *err);

// ---- USB devices

// All commands of the light bar (lightbar.c), and all of the dial (dial.c).
bool use_lightbars(Arena *a, const Command *c, Err *err);
bool use_dials(Arena *a, const Command *c, Err *err);

// ---- the computer (computer.c)

OnMonitor show_power, set_hdr, rotate;
bool show_system(Arena *a, const Command *c, Err *err);
bool set_theme(Arena *a, const Command *c, Err *err);
bool set_taskbar(Arena *a, const Command *c, Err *err);
bool list_color_profiles(Arena *a, const Command *c, Err *err);
bool install_color_profile(Arena *a, const Command *c, Err *err);

// ---- update.c

bool update_program(Arena *a, const Command *c, Err *err);
