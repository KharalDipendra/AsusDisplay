// Picture modes and profiles that go with a program, as the person sets them up. Every change is
// sent to the service, which saves all rules and acts on them.
#pragma once
#include "notice.h"
#include "service/channel.h"
#include "target.h"

typedef struct {
    ProgramRules rules;
    // The name of the rule in effect, or NULL.
    const char *active;
    // How they were before the last removal, for "Undo".
    ProgramRules before;
    // Answers from before the newest rules are old.
    u32 request;
    // To pick from. Empty until asked for.
    InstalledApp *programs;
    size_t program_count;
    Arena arena, before_arena, programs_arena;
} ProgramRulesView;

// Also the list of programs.
void program_rules_take(ProgramRulesView *v, Event *e);
void program_rules_release(ProgramRulesView *v);
void program_rules_ask_programs(void);

void program_rules_enable(ProgramRulesView *v, bool on);
// A model, "all", or NULL for the active one.
void program_rules_set_monitor(ProgramRulesView *v, const char *model);
void program_rules_set_default_mode(ProgramRulesView *v, i32 mode);
void program_rules_set_only_on_monitor(ProgramRulesView *v, bool on);
// An error when there is no name, or `target` is NULL or a brightness.
Notice program_rules_add(ProgramRulesView *v, const char *process, const Target *target);
void program_rules_enable_rule(ProgramRulesView *v, size_t rule, bool on);
Notice program_rules_remove(ProgramRulesView *v, size_t rule);
Notice program_rules_restore(ProgramRulesView *v);
