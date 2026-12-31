// Which picture mode or profile goes with which program.
#pragma once
#include "base/arena.h"
#include "base/error.h"
#include "base/str_list.h"

enum { KEEP_MODE = -1 };

typedef struct {
    const char *id, *name;
    // The name of the program, without path and ".exe".
    const char *process;
    // One of the two: NULL and KEEP_MODE when not set.
    const char *profile;
    i32 mode;
    // A model, "all", or NULL for the monitor that is shown.
    const char *monitor;
    bool enabled;
} ProgramRule;
typedef struct {
    bool enabled;
    // Only while the program's window is on that monitor.
    bool only_when_on_monitor;
    u32 poll_ms;
    // The picture mode while no rule fits.
    i32 default_mode;
    const char *monitor;
    ProgramRule *at;
    size_t count;
} ProgramRules;

ProgramRules program_rules_load(Arena *a);
bool program_rules_save(const ProgramRules *rules, Err *err);
ProgramRules program_rules_copy(Arena *a, const ProgramRules *rules);

// Whether a program that runs is the one a rule means: it has this name, or has it in its own.
// Neither case nor ".exe" at the end matters.
bool program_matches(const char *program, const char *wanted);
bool any_program_matches(const StrList *programs, const char *wanted);

// The rule in effect: the one of the program in front, else the first whose program runs. NULL for
// none. `foreground` may be NULL.
const ProgramRule *program_rules_match(const ProgramRules *rules, const char *foreground,
                                       const StrList *running);
