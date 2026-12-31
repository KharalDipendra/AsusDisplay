#include "program_rules.h"
#include "base/config.h"
#include "base/fields.h"
#include "base/text.h"
#include <string.h>

static const char FILE_NAME[] = "appsync.json";
enum { DEFAULT_POLL_MS = 2000 };

// ---- settings file

static bool read_rule(const Json *j, AppRule *out) {
    Fields f = fields_of(j);
    *out = (AppRule){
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

AppSync appsync_load(Arena *a) {
    const AppSync defaults = {.poll_ms = DEFAULT_POLL_MS, .default_mode = -1};
    Fields f = fields_of(load_json(a, FILE_NAME));
    AppSync c = {
        .enabled = field_bool(&f, "enabled"),
        .poll_ms = (u64)field_int(&f, "poll_interval_ms", 0, INT64_MAX),
        .default_mode = field_optional_u16(&f, "default_mode"),
        .monitor = field_optional_str(&f, "target_monitor"),
        .only_when_on_monitor = field_bool_or(&f, "only_when_on_monitor", false),
    };
    const Json *rules = field_list(&f, "rules");
    if (!f.ok) return defaults;
    c.rules = NEW_ARRAY(a, AppRule, rules->count);
    JSON_EACH (rule, rules)
        if (!read_rule(rule, &c.rules[c.rule_count++])) return defaults;
    return c;
}

static Json *rule_json(Arena *a, const AppRule *r) {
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

bool appsync_save(const AppSync *c, Err *err) {
    Arena t = {0};
    Json *rules = json_array(&t), *j = json_object(&t);
    for (size_t i = 0; i < c->rule_count; i++)
        json_add(rules, rule_json(&t, &c->rules[i]));
    json_set(j, "enabled", json_new_bool(&t, c->enabled));
    json_set(j, "poll_interval_ms", json_new_int(&t, (i64)MIN(c->poll_ms, (u64)INT64_MAX)));
    json_set(j, "default_mode", json_optional_u16(&t, c->default_mode));
    json_set(j, "target_monitor", json_new_str(&t, c->monitor));
    json_set(j, "only_when_on_monitor", json_new_bool(&t, c->only_when_on_monitor));
    json_set(j, "rules", rules);
    bool ok = save_json(FILE_NAME, j, err);
    arena_release(&t);
    return ok;
}

// ---- matching

// Every name gets a number with one bit for each letter or sign in it. A name can only contain
// another one whose bits it has, and that test settles nearly every pair without comparing any
// text. Both cases of a letter have the same bit.
#define BIT(c) (1ull << (((c) & 31) | (~(c) >> 1 & 32)))
#define BITS_4(c) BIT(c), BIT((c) + 1), BIT((c) + 2), BIT((c) + 3)
#define BITS_16(c) BITS_4(c), BITS_4((c) + 4), BITS_4((c) + 8), BITS_4((c) + 12)
#define BITS_64(c) BITS_16(c), BITS_16((c) + 16), BITS_16((c) + 32), BITS_16((c) + 48)
static const u64 LETTER_BITS[256] = {BITS_64(0), BITS_64(64), BITS_64(128), BITS_64(192)};

static u64 letters_in(const char *s) {
    u64 letters = 0;
#pragma GCC unroll 4
    for (; *s; s++)
        letters |= LETTER_BITS[(u8)*s];
    return letters;
}

static bool equal_letters(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (to_lower((u8)a[i]) != to_lower((u8)b[i])) return false;
    return true;
}

// A program name without white space around it. `stem` is the length without ".exe", so "cs2"
// matches "cs2.exe".
typedef struct {
    const char *text;
    size_t len, stem;
} ProgramName;

static ProgramName program_name(const char *s) {
    while (is_space((u8)*s))
        s++;
    size_t len = strlen(s);
    while (len && is_space((u8)s[len - 1]))
        len--;
    bool has_ending = len >= 4 && equal_letters(s + len - 4, ".exe", 4);
    return (ProgramName){s, len, has_ending ? len - 4 : len};
}

static u64 letters_in_stem(const ProgramName *p) {
    u64 letters = 0;
    for (size_t i = 0; i < p->stem; i++)
        letters |= LETTER_BITS[(u8)p->text[i]];
    return letters;
}

static bool contains(const ProgramName *program, const ProgramName *part) {
    for (size_t at = 0; at + part->len <= program->len; at++) {
        if (equal_letters(program->text + at, part->text, part->len)) return true;
    }
    return false;
}

static bool matches(const ProgramName *rule, const char *program) {
    ProgramName p = program_name(program);
    return p.stem
           && ((rule->stem == p.stem && equal_letters(rule->text, p.text, p.stem))
               || contains(&p, rule));
}

// The next rule whose letters the program has all. A 0 ends the list, because nothing can be
// missing from that.
static const u64 *next_possible(const u64 *letters, u64 missing) {
#pragma GCC unroll 4
    while (*letters & missing)
        letters++;
    return letters;
}

// The first rule in the list that any of the programs satisfies, whatever the order of the
// programs.
static const AppRule *match_any(const AppSync *c, const char *const *programs,
                                size_t program_count) {
    enum { BATCH = 64 }; // rules prepared at a time
    for (size_t next = 0; next < c->rule_count;) {
        const AppRule *rules[BATCH];
        ProgramName names[BATCH];
        u64 letters[BATCH
                    + 1]; // apart from the names, because most comparisons look at nothing else
        size_t count = 0;
        for (; next < c->rule_count && count < BATCH; next++) {
            if (!c->rules[next].enabled) continue;
            names[count] = program_name(c->rules[next].process);
            if (!names[count].stem) continue; // a bare ".exe" would match everything
            rules[count] = &c->rules[next];
            letters[count] = letters_in_stem(&names[count]);
            count++;
        }
        size_t best = count;
        letters[count] = 0;
        for (size_t p = 0; p < program_count && best; p++) {
            u64 missing = ~letters_in(programs[p]);
            for (const u64 *l = next_possible(letters, missing); l < letters + best;
                 l = next_possible(l + 1, missing)) {
                if (matches(&names[l - letters], programs[p])) best = (size_t)(l - letters);
            }
        }
        if (best < count) return rules[best];
    }
    return NULL;
}

const AppRule *appsync_match(const AppSync *c, const char *foreground, const StrList *processes) {
    const AppRule *rule = foreground ? match_any(c, &foreground, 1) : NULL;
    return rule ? rule : match_any(c, processes->at, processes->len);
}
