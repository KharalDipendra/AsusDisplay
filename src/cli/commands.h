// What each command does once the command line has been read. A command prints its result itself, as text or as JSON, and returns
// false with the reason in `err` when it fails.
#pragma once
#include "../base/json.h"
#include "../device/monitor.h"
#include "args.h"

// Lets a running app do the work, so the two never talk to a monitor at the same time.
typedef enum { APP_NOT_ASKED, APP_DONE, APP_FAILED } AppAnswer;  // not asked: no app is running, or it does not know the command
AppAnswer run_in_app(Arena *a, const Args *args, Err *err);

bool lightbar_command(Arena *a, const Args *args, Err *err);
bool dial_command(Arena *a, const Args *args, Err *err);
bool icc_command(Arena *a, const Args *args, Err *err);
bool profile_file_command(Arena *a, const Args *args, Err *err);  // every profile command that needs no monitor
bool os_command(Arena *a, const Args *args, Err *err);            // likewise
bool update_command(Arena *a, const Args *args, Err *err);

void list_monitors(Arena *a, const Monitor *monitors, size_t count, bool json);
// Runs a command on one monitor. With --json nothing is printed: the result comes back in `result`.
bool monitor_command(Arena *a, Monitor *m, const Args *args, Json **result, Err *err);

// ---------------------------------------------------------------- output

void print_json(Arena *a, const Json *j);
void print_one_or_all(Arena *a, const Json *list);  // a list with one element prints as that element
void print_padded(const char *text, int width);    // pads to a number of characters, not bytes
void print_monitor_row(i64 index, const char *model, const char *id, const char *connector, const char *serial);  // last two may be NULL
const char *on_off(bool on);
bool parse_on_off(const char *text, bool *on, Err *err);
