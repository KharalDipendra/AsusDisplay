#include "program_rules.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"
#include <string.h>

static const char FILE_NAME[] = "appsync.json";
enum { DEFAULT_POLL_MS = 2000 };

// ---- comparing names

// The name of a program without the white space around it.
typedef struct {
    const char *text;
    // `stem` is the length without ".exe", so that "cs2" is the same program as "cs2.exe".
    size_t len, stem;
} ProgramName;

static bool same_letters(const char *a, const char *b, size_t len) {
    for (size_t i = 0; i < len; i++)
        if (to_lower((u8)a[i]) != to_lower((u8)b[i])) return false;
    return true;
}

static ProgramName program_name(const char *s) {
    while (is_space((u8)*s))
        s++;
    size_t len = strlen(s);
    while (len && is_space((u8)s[len - 1]))
        len--;
    bool has_ending = len >= 4 && same_letters(s + len - 4, ".exe", 4);
    return (ProgramName){s, len, has_ending ? len - 4 : len};
}

static bool contains(const ProgramName *program, const ProgramName *part) {
    for (size_t at = 0; at + part->len <= program->len; at++)
        if (same_letters(program->text + at, part->text, part->len)) return true;
    return false;
}

bool program_matches(const char *program, const char *wanted) {
    ProgramName p = program_name(program), w = program_name(wanted);
    // A bare ".exe" would be part of everything.
    if (!p.stem || !w.stem) return false;
    bool same = p.stem == w.stem && same_letters(p.text, w.text, p.stem);
    return same || contains(&p, &w);
}

bool any_program_matches(const StrList *programs, const char *wanted) {
    for (size_t i = 0; i < programs->len; i++)
        if (program_matches(programs->at[i], wanted)) return true;
    return false;
}

const ProgramRule *program_rules_match(const ProgramRules *rules, const char *foreground,
                                       const StrList *running) {
    const ProgramRule *end = rules->at + rules->count;
    for (const ProgramRule *r = rules->at; foreground && r < end; r++)
        if (r->enabled && program_matches(foreground, r->process)) return r;
    for (const ProgramRule *r = rules->at; r < end; r++)
        if (r->enabled && any_program_matches(running, r->process)) return r;
    return NULL;
}

// ---- the file

static bool read_rule(const Json *j, ProgramRule *out) {
    Fields f = fields_of(j);
    *out = (ProgramRule){
        .id = field_str(&f, "id"),
        .name = field_str(&f, "name"),
        .process = field_str(&f, "process_match"),
        .mode = field_optional_u16(&f, "target_mode"),
        .profile = field_optional_str(&f, "target_profile"),
        .monitor = field_optional_str(&f, "monitor"),
        .enabled = field_bool(&f, "enabled"),
    };
    return f.ok;
}

ProgramRules program_rules_load(Arena *a) {
    const ProgramRules defaults = {.poll_ms = DEFAULT_POLL_MS, .default_mode = KEEP_MODE};
    Fields f = fields_of(load_json(a, FILE_NAME));
    i64 poll_ms = field_int(&f, "poll_interval_ms", 0, INT64_MAX);
    ProgramRules r = {
        .enabled = field_bool(&f, "enabled"),
        .poll_ms = (u32)MIN(poll_ms, UINT32_MAX),
        .default_mode = field_optional_u16(&f, "default_mode"),
        .monitor = field_optional_str(&f, "target_monitor"),
        .only_when_on_monitor = field_bool_or(&f, "only_when_on_monitor", false),
    };
    const Json *list = field_list(&f, "rules");
    if (!f.ok) return defaults;
    r.at = NEW_ARRAY(a, ProgramRule, list->count);
    JSON_EACH (item, list)
        if (!read_rule(item, &r.at[r.count++])) return defaults;
    return r;
}

static Json *rule_json(Arena *a, const ProgramRule *r) {
    Json *j = json_object(a);
    json_set(j, "id", json_new_str(a, r->id));
    json_set(j, "name", json_new_str(a, r->name));
    json_set(j, "process_match", json_new_str(a, r->process));
    json_set(j, "target_mode", json_optional_u16(a, r->mode));
    json_set(j, "target_profile", json_new_str(a, r->profile));
    json_set(j, "monitor", json_new_str(a, r->monitor));
    json_set(j, "enabled", json_new_bool(a, r->enabled));
    return j;
}

bool program_rules_save(const ProgramRules *rules, Err *err) {
    Arena t = {0};
    Json *list = json_array(&t), *j = json_object(&t);
    for (size_t i = 0; i < rules->count; i++)
        json_add(list, rule_json(&t, &rules->at[i]));
    json_set(j, "enabled", json_new_bool(&t, rules->enabled));
    json_set(j, "poll_interval_ms", json_new_int(&t, rules->poll_ms));
    json_set(j, "default_mode", json_optional_u16(&t, rules->default_mode));
    json_set(j, "target_monitor", json_new_str(&t, rules->monitor));
    json_set(j, "only_when_on_monitor", json_new_bool(&t, rules->only_when_on_monitor));
    json_set(j, "rules", list);
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}

ProgramRules program_rules_copy(Arena *a, const ProgramRules *rules) {
    ProgramRules copy = *rules;
    copy.monitor = str_dup(a, rules->monitor);
    copy.at = NEW_ARRAY(a, ProgramRule, rules->count);
    for (size_t i = 0; i < rules->count; i++) {
        ProgramRule *r = &copy.at[i];
        *r = rules->at[i];
        r->id = str_dup(a, r->id);
        r->name = str_dup(a, r->name);
        r->process = str_dup(a, r->process);
        r->profile = str_dup(a, r->profile);
        r->monitor = str_dup(a, r->monitor);
    }
    return copy;
}
