// Reads the command line. Answers, complaints and suggestions are worded like those of version 1.2,
// so scripts that look at them keep working.
#include "grammar.h"
#include "base/buf.h"
#include "base/console.h"
#include "base/file.h"
#include "base/number.h"
#include "base/text.h"
#include "base/utf8.h"
#include "version.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    Arena *a;
    const char *const *words;
    size_t count, next;
    Args *args;
    const char *message; // what to print when there is nothing to run; a later message replaces an
                         // earlier one
    int exit_code;
    bool in_help; // the help command itself takes no --help
} Parser;

// One command on the way down: "asusdisplay" first, then "profile", then "save". Every one takes
// its own set of options.
typedef struct {
    const Command *command;
    const char *path; // "asusdisplay profile"
    OptionId used[MAX_OPTIONS];
    size_t used_count;
    size_t given;     // arguments seen
    size_t settled;   // arguments checked and stored
    bool only_values; // after "--"
    // The newest value is checked when the next word arrives, so a misspelled option is reported
    // before a bad value.
    OptionId open_option; // OPT_NONE when an argument is open
    bool is_open;
    const char *open_text; // NULL while the option still waits for its value
} Level;

static bool is_used(const Level *l, OptionId id) {
    for (size_t i = 0; i < l->used_count; i++)
        if (l->used[i] == id) return true;
    return false;
}
static void mark_used(Level *l, OptionId id) {
    if (!is_used(l, id)) l->used[l->used_count++] = id;
}
static void forget_used(Level *l, OptionId id) {
    size_t kept = 0;
    for (size_t i = 0; i < l->used_count; i++)
        if (l->used[i] != id) l->used[kept++] = l->used[i];
    l->used_count = kept;
}

static bool waits_for_value(const Level *l) {
    return l->is_open && !l->open_text;
}

// ---- complaints

// All of these return false, so a caller can `return reject(...)`. `tip` and `usage` may be NULL.
static bool reject(Parser *p, const char *reason, const char *tip, const char *usage) {
    Buf b = {.arena = p->a};
    buf_fmt(&b, "error: %s\n\n", reason);
    if (tip) buf_fmt(&b, "  tip: %s\n\n", tip);
    if (usage) buf_fmt(&b, "Usage: %s\n", usage);
    if (!p->in_help) buf_fmt(&b, "%sFor more information, try '--help'.\n", usage ? "\n" : "");
    p->message = buf_str(&b);
    p->exit_code = 2;
    return false;
}

static const char *usage_of(Parser *p, const Level *l) {
    return plain_usage(p->a, l->command, l->path);
}

// Usage line that names the options in question instead of saying [OPTIONS].
static const char *usage_with_options(Parser *p, const Level *l) {
    const Command *c = l->command;
    Buf b = {.arena = p->a};
    buf_puts(&b, l->path);
    for (size_t i = 0; i < l->used_count; i++)
        buf_fmt(&b, " %s", option_label(p->a, l->used[i]));
    for (size_t i = 0; c->arguments[i].name; i++) {
        bool required = !c->arguments[i].optional || i < l->settled;
        buf_fmt(&b, " %s", argument_label(p->a, &c->arguments[i], required));
    }
    if (c->children) buf_puts(&b, " <COMMAND>");
    return buf_str(&b);
}

// Options every command takes are declared at the top level and belong to it alone.
static bool belongs_to(const Command *c, OptionId id) {
    if (c == &ROOT) return id >= FIRST_COMMON && id <= LAST_COMMON;
    return id == c->own_option;
}

// For a switch that was given a value ("--json=1"). Once something of the command itself was used,
// its arguments and options are shown as one group: <NAME|FILE|--dwc>.
static const char *usage_for_switch(Parser *p, const Level *l, OptionId culprit) {
    const Command *c = l->command;
    Level shown = *l;
    mark_used(&shown, culprit);
    bool grouped = l->settled > 0;
    for (size_t i = 0; i < l->used_count; i++)
        grouped |= belongs_to(c, l->used[i]);
    if (!grouped) return usage_with_options(p, &shown);

    Buf b = {.arena = p->a};
    buf_puts(&b, l->path);
    for (size_t i = 0; i < shown.used_count; i++) {
        if (!belongs_to(c, shown.used[i])) buf_fmt(&b, " %s", option_label(p->a, shown.used[i]));
    }
    const char *separator = " <";
    for (const Argument *arg = c->arguments; arg->name; arg++) {
        buf_fmt(&b, "%s%s", separator, arg->name);
        separator = "|";
    }
    for (OptionId id = OPT_NONE + 1; id < MAX_OPTIONS; id++) {
        if (!belongs_to(c, id)) continue;
        buf_fmt(&b, "%s%s", separator, option_label(p->a, id));
        separator = "|";
    }
    buf_puts(&b, c->children ? "> <COMMAND>" : ">");
    return buf_str(&b);
}

// ---- suggestions

// Jaro similarity: the share of characters two words have in common at roughly the same place, 0
// to 1.
static double similarity(const char *x, const char *y) {
    enum { LONGEST = 64 };
    size_t n = strlen(x), m = strlen(y);
    if (!n || !m || n > LONGEST || m > LONGEST) return 0;
    size_t half = MAX(n, m) / 2, reach = half ? half - 1 : 0;
    bool x_matched[LONGEST] = {0}, y_matched[LONGEST] = {0};
    size_t matches = 0;
    for (size_t i = 0; i < n; i++) {
        for (size_t j = i > reach ? i - reach : 0; j < MIN(m, i + reach + 1); j++) {
            if (x[i] != y[j] || y_matched[j]) continue;
            x_matched[i] = y_matched[j] = true;
            matches++;
            break;
        }
    }
    if (!matches) return 0;
    size_t out_of_order = 0;
    for (size_t i = 0, j = 0; i < n; i++) {
        if (!x_matched[i]) continue;
        while (!y_matched[j])
            j++;
        out_of_order += x[i] != y[j++];
    }
    double common = (double)matches;
    return (common / (double)n + common / (double)m
            + (common - (double)(out_of_order / 2)) / common)
           / 3.0;
}

#define SIMILAR_ENOUGH 0.7

static OptionId similar_option(const Command *c, const char *name) {
    OptionId ids[MAX_OPTIONS], best = OPT_NONE;
    size_t count = options_of(c, ids);
    double best_score = SIMILAR_ENOUGH;
    for (size_t i = 0; i < count; i++) {
        double score = similarity(name, option_info(ids[i])->name);
        if (score > SIMILAR_ENOUGH && score >= best_score) {
            best = ids[i];
            best_score = score;
        }
    }
    return best;
}

// Someone may have typed the option of a command in front of it: "--chek update". Looks at the
// commands named further on.
static const char *option_of_later_command(Parser *p, const Command *c, const char *name) {
    for (size_t i = p->next; i < p->count; i++) {
        for (const Command *child = c->children; child && child->name; child++) {
            OptionId id = str_eq(child->name, p->words[i]) ? similar_option(child, name) : OPT_NONE;
            if (id) return str_fmt(p->a, "'%s --%s' exists", child->name, option_info(id)->name);
        }
    }
    return NULL;
}

typedef struct {
    const char *name;
    double score;
} Candidate;

// Keeps the list sorted, the most similar name last.
static void add_candidate(Candidate *list, size_t *count, const char *name, const char *typed) {
    double score = similarity(typed, name);
    if (score <= SIMILAR_ENOUGH) return;
    size_t at = *count;
    for (; at > 0 && list[at - 1].score > score; at--)
        list[at] = list[at - 1];
    list[at] = (Candidate){name, score};
    (*count)++;
}

// "a similar subcommand exists: 'list'", or NULL.
static const char *similar_commands(Parser *p, const Command *c, const char *typed) {
    Candidate list[64];
    size_t count = 0;
    for (const Command *child = c->children; child->name && count + 2 <= COUNT(list); child++) {
        add_candidate(list, &count, child->name, typed);
        if (child->alias) add_candidate(list, &count, child->alias, typed);
    }
    if (!count) return NULL;
    Buf b = {.arena = p->a};
    buf_puts(&b, count == 1 ? "a similar subcommand exists: " : "some similar subcommands exist: ");
    for (size_t i = 0; i < count; i++)
        buf_fmt(&b, "%s'%s'", i ? ", " : "", list[i].name);
    return buf_str(&b);
}

// ---- values

static const char *printable(Parser *p, const char *s) {
    return utf8_clean(p->a, (const u8 *)s, strlen(s));
}

static bool invalid_value(Parser *p, const char *text, const char *label, const char *why) {
    return reject(p, str_fmt(p->a, "invalid value '%s' for '%s': %s", text, label, why), NULL,
                  NULL);
}

static bool missing_value(Parser *p, const char *label) {
    return reject(p, str_fmt(p->a, "a value is required for '%s' but none was supplied", label),
                  NULL, NULL);
}

// A whole number with an optional sign. Returns the reason when it is none, or NULL.
static const char *read_integer(Arena *a, const char *text, i64 max, u32 *out) {
    if (!*text) return "cannot parse integer from empty string";
    const char *digits = text + (*text == '-' || *text == '+');
    if (!*digits) return "invalid digit found in string";
    for (const char *c = digits; *c; c++)
        if (!is_digit(*c)) return "invalid digit found in string";
    errno = 0;
    long long value = strtoll(text, NULL, 10);
    if (errno == ERANGE)
        return value < 0 ? "number too small to fit in target type"
                         : "number too large to fit in target type";
    if (value < 0 || value > max)
        return str_fmt(a, "%lld is not in 0..=%lld", value, (long long)max);
    *out = (u32)value;
    return NULL;
}

static const char *read_real(const char *text, double *out) {
    if (!*text) return "cannot parse float from empty string";
    const char *word = text + (*text == '-' || *text == '+');
    bool is_word = str_eqi(word, "nan") || str_eqi(word, "inf") || str_eqi(word, "infinity");
    // strtod also knows hexadecimal, which does not belong here.
    bool is_decimal = strspn(word, "0123456789.eE+-") == strlen(word);
    return (is_word || is_decimal) && parse_double(text, out) ? NULL : "invalid float literal";
}

// Checks one value against its kind. `number` and `real` get the result for the kinds that have
// one.
static bool read_value(Parser *p, const Level *l, ValueKind kind, const char *label,
                       const char *text, u32 *number, double *real) {
    if (kind == VALUE_PATH) return *text || missing_value(p, label);
    if (!str_eq(printable(p, text), text))
        return reject(p, "invalid UTF-8 was detected in one or more arguments", NULL,
                      usage_of(p, l));
    const char *problem = NULL;
    switch (kind) {
    case VALUE_TEXT:
    case VALUE_PATH: break;
    case VALUE_U8: problem = read_integer(p->a, text, UINT8_MAX, number); break;
    case VALUE_U16: problem = read_integer(p->a, text, UINT16_MAX, number); break;
    case VALUE_U32: problem = read_integer(p->a, text, UINT32_MAX, number); break;
    case VALUE_REAL: problem = read_real(text, real); break;
    }
    return !problem || invalid_value(p, text, label, problem);
}

static bool store_option(Parser *p, const Level *l, OptionId id, const char *text) {
    Args *args = p->args;
    const Option *o = option_info(id);
    u32 number = 0;
    double real = 0;
    if (o->value && !read_value(p, l, o->kind, option_label(p->a, id), text, &number, &real))
        return false;
    switch (id) {
    case OPT_DISPLAY: args->display = text; break;
    case OPT_ALL: args->all = true; break;
    case OPT_FORCE: args->force = true; break;
    case OPT_BUS: args->bus = number; break;
    case OPT_SLEEP_MULT: args->sleep_mult = real; break;
    case OPT_NO_CACHE: args->no_cache = true; break;
    case OPT_JSON: args->json = true; break;
    case OPT_VERBOSE: args->verbose = true; break;
    case OPT_DWC: args->dwc = true; break;
    case OPT_DOWNLOAD: args->download = text; break;
    case OPT_OUT: args->out = text; break;
    case OPT_CHECK: args->check = true; break;
    default: break;
    }
    return true;
}

static bool use_option(Parser *p, Level *l, OptionId id, const char *text) {
    if (is_used(l, id)) {
        forget_used(l, id);
        const char *reason = str_fmt(p->a, "the argument '%s' cannot be used multiple times",
                                     option_label(p->a, id));
        return reject(p, reason, NULL, usage_of(p, l));
    }
    mark_used(l, id);
    return store_option(p, l, id, text);
}

// Checks and stores the open value.
static bool settle(Parser *p, Level *l) {
    if (!l->is_open) return true;
    l->is_open = false;
    if (l->open_option) {
        if (!l->open_text) return missing_value(p, option_label(p->a, l->open_option));
        return use_option(p, l, l->open_option, l->open_text);
    }
    size_t index = l->settled++;
    const Argument *arg = &l->command->arguments[index];
    p->args->text[index] = l->open_text;
    return read_value(p, l, arg->kind, argument_label(p->a, arg, !arg->optional), l->open_text,
                      &p->args->number[index], NULL);
}

// ---- options

static OptionId find_option(const Command *c, const char *name, size_t len) {
    OptionId ids[MAX_OPTIONS];
    size_t count = options_of(c, ids);
    for (size_t i = 0; i < count; i++) {
        const char *known = option_info(ids[i])->name;
        if (strlen(known) == len && memcmp(known, name, len) == 0) return ids[i];
    }
    return OPT_NONE;
}

static OptionId find_letter(const Command *c, char letter) {
    OptionId ids[MAX_OPTIONS];
    size_t count = options_of(c, ids);
    for (size_t i = 0; i < count; i++)
        if (letter && option_info(ids[i])->letter == letter) return ids[i];
    return OPT_NONE;
}

static bool show_help(Parser *p, const Command *c, const char *path) {
    p->message = help_text(p->a, c, path);
    p->exit_code = 0;
    return false;
}

static bool use_switch(Parser *p, Level *l, OptionId id) {
    if (!settle(p, l)) return false;
    if (id == OPT_HELP) return show_help(p, l->command, l->path);
    if (id == OPT_VERSION) {
        p->message = "asusdisplay " ASUSDISPLAY_VERSION "\n";
        p->exit_code = 0;
        return false;
    }
    return use_option(p, l, id, NULL);
}

// `text` is what was attached to the option, or NULL when the value is the next word.
static bool open_option(Parser *p, Level *l, OptionId id, const char *text) {
    if (!settle(p, l)) return false;
    if (text) return use_option(p, l, id, text);
    l->is_open = true;
    l->open_option = id;
    l->open_text = NULL;
    return true;
}

static const char *dashes_tip(Parser *p, const Level *l, const char *word) {
    return l->command->arguments[0].name
               ? str_fmt(p->a, "to pass '%s' as a value, use '-- %s'", word, word)
               : NULL;
}

static bool unknown_long_option(Parser *p, Level *l, const char *name) {
    settle(p, l); // its complaint is replaced by this one
    const char *word = str_fmt(p->a, "--%s", name), *tip;
    OptionId similar = similar_option(l->command, name);
    if (similar) {
        mark_used(l, similar);
        tip = str_fmt(p->a, "a similar argument exists: '--%s'", option_info(similar)->name);
    } else {
        tip = option_of_later_command(p, l->command, name);
        if (!tip) tip = dashes_tip(p, l, word);
    }
    const char *usage = l->used_count || l->settled ? usage_with_options(p, l) : usage_of(p, l);
    return reject(p, str_fmt(p->a, "unexpected argument '%s' found", word), tip, usage);
}

// --name, --name=value or --name value
static bool long_option(Parser *p, Level *l, const char *word) {
    const char *equals = strchr(word, '=');
    size_t len = equals ? (size_t)(equals - word) : strlen(word);
    OptionId id = find_option(l->command, word, len);
    if (!id) return unknown_long_option(p, l, utf8_clean(p->a, (const u8 *)word, len));
    if (option_info(id)->value) return open_option(p, l, id, equals ? equals + 1 : NULL);
    if (!equals) return use_switch(p, l, id);
    const char *usage = usage_for_switch(p, l, id);
    settle(p, l);
    const char *reason = str_fmt(p->a,
                                 "unexpected value '%s' for '%s' found; no more were expected",
                                 printable(p, equals + 1), option_label(p->a, id));
    return reject(p, reason, NULL, usage);
}

// One or more letters: -a, -av, -b5, -b=5, -ab 5
static bool short_options(Parser *p, Level *l, const char *letters) {
    for (const char *c = letters; *c; c++) {
        OptionId id = find_letter(l->command, *c);
        if (!id) {
            const char *rest = c;
            u32 character = utf8_next(&rest);
            char text[8] = "-";
            text[1 + utf8_put(text + 1, character)] = 0;
            settle(p, l);
            return reject(p, str_fmt(p->a, "unexpected argument '%s' found", text),
                          dashes_tip(p, l, text), usage_of(p, l));
        }
        if (option_info(id)->value) {
            const char *rest = c + 1;
            if (*rest) return open_option(p, l, id, rest + (*rest == '='));
            return open_option(p, l, id, NULL);
        }
        if (!use_switch(p, l, id)) return false;
    }
    return true;
}

// "-5" is a value where the next argument may be negative, unless every letter is a known option.
static bool is_negative_value(const Level *l, const char *word) {
    if (l->given >= argument_count(l->command) || !l->command->arguments[l->given].may_be_negative)
        return false;
    if (word[1] == '-') return !find_option(l->command, word + 2, strcspn(word + 2, "="));
    for (const char *c = word + 1; *c; c++)
        if (!find_letter(l->command, *c)) return true;
    return false;
}

// ---- commands and arguments

// "help profile save" shows what "profile save --help" shows.
static bool help_command(Parser *p, const Command *c, const char *path) {
    for (; p->next < p->count; p->next++) {
        const char *word = p->words[p->next];
        const Command *child = find_child(c, word);
        if (!child) {
            const char *reason = str_fmt(p->a, "unrecognized subcommand '%s'", printable(p, word));
            p->in_help = c->id == CMD_HELP;
            return reject(p, reason, NULL, plain_usage(p->a, c, path));
        }
        c = child;
        path = str_fmt(p->a, "%s %s", path, child->name);
    }
    return show_help(p, c, path);
}

static bool one_word_too_many(Parser *p, Level *l, const char *word) {
    const Command *c = l->command;
    const char *shown = printable(p, word);
    settle(p, l);
    if (l->only_values && find_child(c, word)) {
        const char *tip = str_fmt(
            p->a, "subcommand '%s' exists; to use it, remove the '--' before it", shown);
        return reject(p, str_fmt(p->a, "unexpected argument '%s' found", shown), tip,
                      usage_of(p, l));
    }
    if (c->children) {
        return reject(p, str_fmt(p->a, "unrecognized subcommand '%s'", shown),
                      similar_commands(p, c, shown), usage_of(p, l));
    }
    return reject(p, str_fmt(p->a, "unexpected argument '%s' found", shown), NULL, usage_of(p, l));
}

static bool take_argument(Parser *p, Level *l, const char *word) {
    if (l->given >= argument_count(l->command)) return one_word_too_many(p, l, word);
    if (!settle(p, l)) return false;
    l->given++;
    l->is_open = true;
    l->open_option = OPT_NONE;
    l->open_text = word;
    return true;
}

static bool missing_command(Parser *p, const Level *l) {
    if (!l->used_count) {
        show_help(p, l->command, l->path);
        p->exit_code = 2;
        return false;
    }
    Buf b = {.arena = p->a};
    buf_fmt(&b, "'%s' requires a subcommand but one was not provided\n  [subcommands: ", l->path);
    for (const Command *child = l->command->children; child->name; child++) {
        buf_fmt(&b, "%s%s", child == l->command->children ? "" : ", ", child->name);
        if (child->alias) buf_fmt(&b, ", %s", child->alias);
    }
    buf_putc(&b, ']');
    return reject(p, buf_str(&b), NULL, usage_of(p, l));
}

// Everything has been read: is anything missing?
static bool is_complete(Parser *p, Level *l) {
    if (l->command->children) return missing_command(p, l);
    Buf missing = {.arena = p->a};
    for (const Argument *arg = &l->command->arguments[l->settled]; arg->name; arg++) {
        if (!arg->optional) buf_fmt(&missing, "\n  %s", argument_label(p->a, arg, true));
    }
    if (missing.len) {
        const char *reason = str_fmt(p->a, "the following required arguments were not provided:%s",
                                     buf_str(&missing));
        return reject(p, reason, NULL, usage_with_options(p, l));
    }
    p->args->command = l->command->id;
    return true;
}

static bool parse_level(Parser *p, const Command *c, const char *path) {
    Level l = {.command = c, .path = path};
    while (p->next < p->count) {
        const char *word = p->words[p->next++];
        const Command *child = l.only_values || waits_for_value(&l) ? NULL : find_child(c, word);
        if (child && child->id == CMD_HELP) return help_command(p, c, path);
        if (child) {
            bool settled = settle(p, &l); // what the inner command has to say goes first
            return parse_level(p, child, str_fmt(p->a, "%s %s", path, child->name)) && settled;
        }
        bool is_option = !l.only_values && word[0] == '-' && word[1];
        if (is_option && str_eq(word, "--")) {
            l.only_values = true;
        } else if (is_option && !is_negative_value(&l, word)) {
            if (!(word[1] == '-' ? long_option(p, &l, word + 2) : short_options(p, &l, word + 1)))
                return false;
        } else if (!l.only_values && waits_for_value(&l)) {
            l.open_text = word;
        } else if (!take_argument(p, &l, word)) {
            return false;
        }
    }
    return settle(p, &l) && is_complete(p, &l);
}

bool args_parse(Arena *a, const char *const *words, size_t count, Args *out, int *exit_code) {
    *out = (Args){.bus = -1, .sleep_mult = 1.0};
    Parser p = {.a = a, .words = words, .count = count, .next = 1, .args = out};
    // Usage lines show how the program was started: "asusdisplay.exe" on Windows, or whatever
    // someone renamed it to.
    const char *started_as = count ? path_name(words[0]) : "";
    if (parse_level(&p, &ROOT, *started_as ? started_as : ROOT.name)) return true;
    if (p.exit_code)
        err_fmt("%s", p.message);
    else
        out_puts(p.message);
    *exit_code = p.exit_code;
    return false;
}
