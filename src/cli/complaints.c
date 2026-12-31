#include "help.h"
#include "parser.h"
#include "suggest.h"
#include "base/buf.h"
#include "base/text.h"
#include "base/utf8.h"
#include <string.h>

const char *printable(Parser *p, const char *text) {
    return utf8_clean(p->a, (const u8 *)text, strlen(text));
}

bool reject(Parser *p, const char *reason, const char *tip, const char *usage) {
    Buf b = {.arena = p->a};
    buf_fmt(&b, "error: %s\n\n", reason);
    if (tip) buf_fmt(&b, "  tip: %s\n\n", tip);
    if (usage) buf_fmt(&b, "Usage: %s\n", usage);
    if (!p->in_help) buf_fmt(&b, "%sFor more information, try '--help'.\n", usage ? "\n" : "");
    p->message = buf_str(&b);
    p->exit_code = 2;
    return false;
}

// ---- usage

const char *usage_of(Parser *p, const Level *l) {
    return plain_usage(p->a, l->syntax, l->path);
}

const char *usage_with_options(Parser *p, const Level *l) {
    const Syntax *s = l->syntax;
    Buf b = {.arena = p->a};
    buf_puts(&b, l->path);
    for (size_t i = 0; i < l->used.count; i++)
        buf_fmt(&b, " %s", option_label(p->a, l->used.at[i]));
    for (size_t i = 0; i < s->argument_count; i++) {
        bool is_required = !s->arguments[i].is_optional || i < l->settled;
        buf_fmt(&b, " %s", argument_label(p->a, &s->arguments[i], is_required));
    }
    if (s->children) buf_puts(&b, " <COMMAND>");
    return buf_str(&b);
}

// Options that every command takes are declared at the top and belong to it alone.
static bool belongs_to(const Syntax *s, OptionId id) {
    if (s == &ROOT) return id >= FIRST_COMMON && id <= LAST_COMMON;
    return id == s->own_option;
}

static bool uses_something_of_its_own(const Level *l) {
    for (size_t i = 0; i < l->used.count; i++)
        if (belongs_to(l->syntax, l->used.at[i])) return true;
    return l->settled > 0;
}

// Once something of the command itself was used, its arguments and options are shown as one group:
// <NAME|FILE|--dwc>.
const char *usage_for_switch(Parser *p, const Level *l, OptionId culprit) {
    const Syntax *s = l->syntax;
    Level shown = *l;
    options_add(&shown.used, culprit);
    if (!uses_something_of_its_own(l)) return usage_with_options(p, &shown);

    Buf b = {.arena = p->a};
    buf_puts(&b, l->path);
    for (size_t i = 0; i < shown.used.count; i++) {
        OptionId id = shown.used.at[i];
        if (!belongs_to(s, id)) buf_fmt(&b, " %s", option_label(p->a, id));
    }
    const char *separator = " <";
    for (size_t i = 0; i < s->argument_count; i++) {
        buf_fmt(&b, "%s%s", separator, s->arguments[i].name);
        separator = "|";
    }
    for (OptionId id = OPT_NONE + 1; id < OPTION_COUNT; id++) {
        if (!belongs_to(s, id)) continue;
        buf_fmt(&b, "%s%s", separator, option_label(p->a, id));
        separator = "|";
    }
    buf_puts(&b, s->children ? "> <COMMAND>" : ">");
    return buf_str(&b);
}

// ---- complaints with a tip

const char *dashes_tip(Parser *p, const Level *l, const char *word) {
    if (!l->syntax->argument_count) return NULL;
    return str_fmt(p->a, "to pass '%s' as a value, use '-- %s'", word, word);
}

bool reject_missing_value(Parser *p, const char *label) {
    const char *reason = str_fmt(p->a, "a value is required for '%s' but none was supplied", label);
    return reject(p, reason, NULL, NULL);
}

bool reject_unknown_option(Parser *p, Level *l, const char *name) {
    const char *word = str_fmt(p->a, "--%s", name), *tip;
    OptionId similar = similar_option(l->syntax, name);
    if (similar) {
        options_add(&l->used, similar);
        tip = str_fmt(p->a, "a similar argument exists: '--%s'", option_info(similar)->name);
    } else {
        tip = option_of_later_command(p->a, l->syntax, name, p->words + p->next,
                                      p->count - p->next);
        if (!tip) tip = dashes_tip(p, l, word);
    }
    bool is_plain = !l->used.count && !l->settled;
    return reject(p, str_fmt(p->a, "unexpected argument '%s' found", word), tip,
                  is_plain ? usage_of(p, l) : usage_with_options(p, l));
}

bool reject_word(Parser *p, const Level *l, const char *word) {
    const char *shown = printable(p, word), *tip = NULL;
    if (l->only_values && find_child(l->syntax, word)) {
        tip = str_fmt(p->a, "subcommand '%s' exists; to use it, remove the '--' before it", shown);
    } else if (l->syntax->children) {
        return reject(p, str_fmt(p->a, "unrecognized subcommand '%s'", shown),
                      similar_commands(p->a, l->syntax, shown), usage_of(p, l));
    }
    return reject(p, str_fmt(p->a, "unexpected argument '%s' found", shown), tip, usage_of(p, l));
}

bool reject_missing_command(Parser *p, const Level *l) {
    Buf b = {.arena = p->a};
    buf_fmt(&b, "'%s' requires a subcommand but one was not provided\n  [subcommands: ", l->path);
    for (const Syntax *child = l->syntax->children; child->name; child++) {
        buf_fmt(&b, "%s%s", child == l->syntax->children ? "" : ", ", child->name);
        if (child->alias) buf_fmt(&b, ", %s", child->alias);
    }
    buf_putc(&b, ']');
    return reject(p, buf_str(&b), NULL, usage_of(p, l));
}
