// What the schedule and the rules for programs have in common: what a rule does when it applies,
// and the numbers that tell rules apart.
#pragma once
#include "base/arena.h"

typedef enum { TARGET_PROFILE, TARGET_BRIGHTNESS, TARGET_MODE } TargetKind;
typedef struct {
    TargetKind kind;
    const char *profile;
    u16 value;
} Target;

// Both kinds of rule have a field for a profile and one for a value, of which `value_kind` says
// what it is. Sets the one that `t` is about. False when it is about something else: `t` may be
// NULL and the name of the profile empty.
bool target_store(Arena *arena, const Target *t, TargetKind value_kind, const char **profile,
                  i32 *value);

// 4 for "sched-2200-4", 0 when there is none.
u64 number_in_id(const char *id);
