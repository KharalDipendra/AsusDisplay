#include "program_rules_view.h"
#include "base/array.h"
#include "base/text.h"
#include <string.h>

static void take_programs(ProgramRulesView *v, Event *e) {
    v->programs = e->programs.at;
    v->program_count = e->programs.count;
    arena_move(&v->programs_arena, &e->arena);
}

void program_rules_take(ProgramRulesView *v, Event *e) {
    if (e->kind == EVENT_PROGRAMS) {
        take_programs(v, e);
        return;
    }
    if (e->answers < v->request) return;
    v->rules = e->program_rules.rules;
    v->active = e->program_rules.active;
    arena_move(&v->arena, &e->arena);
}

void program_rules_release(ProgramRulesView *v) {
    arena_release(&v->arena);
    arena_release(&v->before_arena);
    arena_release(&v->programs_arena);
}

void program_rules_ask_programs(void) {
    request_send((Request){.kind = REQUEST_LIST_PROGRAMS});
}

// ---- what is true of all rules

static void send(ProgramRulesView *v) {
    Request r = {.kind = REQUEST_PROGRAM_RULES};
    r.program_rules = program_rules_copy(&r.arena, &v->rules);
    v->request = request_send(r);
}

void program_rules_enable(ProgramRulesView *v, bool on) {
    v->rules.enabled = on;
    send(v);
}

void program_rules_set_monitor(ProgramRulesView *v, const char *model) {
    v->rules.monitor = str_dup(&v->arena, model);
    send(v);
}

void program_rules_set_default_mode(ProgramRulesView *v, i32 mode) {
    v->rules.default_mode = mode;
    send(v);
}

void program_rules_set_only_on_monitor(ProgramRulesView *v, bool on) {
    v->rules.only_when_on_monitor = on;
    send(v);
}

// ---- the rules

static char *without_exe(Arena *arena, const char *process) {
    static const char SUFFIX[] = ".exe";
    char *name = str_dup(arena, process);
    while (str_ends(name, SUFFIX))
        name[strlen(name) - strlen(SUFFIX)] = 0;
    return name;
}

static const char *new_id(Arena *arena, const ProgramRules *rules) {
    u64 highest = 0;
    for (size_t i = 0; i < rules->count; i++)
        highest = MAX(highest, number_in_id(rules->at[i].id));
    return str_fmt(arena, "rule-%llu", (unsigned long long)highest + 1);
}

Notice program_rules_add(ProgramRulesView *v, const char *process, const Target *target) {
    ProgramRules *rules = &v->rules;
    Arena *arena = &v->arena;
    ProgramRule rule = {.mode = KEEP_MODE, .enabled = true};
    if (is_blank(process) || !target_store(arena, target, TARGET_MODE, &rule.profile, &rule.mode))
        return notice_error("Type an app name and pick a picture mode or profile");
    rule.process = str_trim(arena, process);
    rule.name = without_exe(arena, rule.process);
    rule.id = new_id(arena, rules);
    rules->at = array_with_gap(arena, rules->at, rules->count, rules->count, sizeof rule);
    rules->at[rules->count++] = rule;
    send(v);
    return (Notice){0};
}

void program_rules_enable_rule(ProgramRulesView *v, size_t rule, bool on) {
    if (rule >= v->rules.count) return;
    v->rules.at[rule].enabled = on;
    send(v);
}

Notice program_rules_remove(ProgramRulesView *v, size_t rule) {
    ProgramRules *rules = &v->rules;
    if (rule >= rules->count) return (Notice){0};
    arena_reset(&v->before_arena);
    v->before = program_rules_copy(&v->before_arena, rules);
    array_remove(rules->at, rules->count--, rule, sizeof *rules->at);
    send(v);
    return notice_with_undo(UNDO_PROGRAM_RULE, "Removed rule \"%s\"", v->before.at[rule].name);
}

Notice program_rules_restore(ProgramRulesView *v) {
    v->rules = program_rules_copy(&v->arena, &v->before);
    send(v);
    return notice_done("Restored AppSync rules");
}
