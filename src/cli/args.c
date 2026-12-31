#include "args.h"
#include "help.h"
#include "parser.h"
#include "base/buf.h"
#include "base/console.h"
#include "base/file.h"
#include "base/text.h"
#include "base/utf8.h"
#include "version.h"
#include <string.h>

// ---- the open value

static bool waits_for_value(const Level *l) {
    return l->is_open && !l->open_text;
}

// `text` is NULL for a switch.
static bool use_option(Parser *p, Level *l, OptionId id, const char *text) {
    const Option *o = option_info(id);
    const char *label = option_label(p->a, id);
    if (options_have(&l->used, id)) {
        options_remove(&l->used, id);
        return reject(p, str_fmt(p->a, "the argument '%s' cannot be used multiple times", label),
                      NULL, usage_of(p, l));
    }
    options_add(&l->used, id);
    if (o->value) return read_value(p, l, o->kind, label, text, &p->options[id]);
    p->options[id].is_given = true;
    return true;
}

static bool use_argument(Parser *p, Level *l, const char *text) {
    size_t index = l->settled++;
    const Argument *arg = &l->syntax->arguments[index];
    const char *label = argument_label(p->a, arg, !arg->is_optional);
    return read_value(p, l, arg->kind, label, text, &p->arguments[index]);
}

// Checks and stores the open value.
static bool settle(Parser *p, Level *l) {
    if (!l->is_open) return true;
    l->is_open = false;
    if (!l->open_option) return use_argument(p, l, l->open_text);
    if (!l->open_text) return reject_missing_value(p, option_label(p->a, l->open_option));
    return use_option(p, l, l->open_option, l->open_text);
}

static bool open_value(Parser *p, Level *l, OptionId option, const char *text) {
    if (!settle(p, l)) return false;
    l->is_open = true;
    l->open_option = option;
    l->open_text = text;
    return true;
}

// ---- options

static OptionId find_option(const Syntax *s, const char *name, size_t len) {
    OptionList options = options_of(s);
    for (size_t i = 0; i < options.count; i++) {
        const char *known = option_info(options.at[i])->name;
        if (strlen(known) == len && memcmp(known, name, len) == 0) return options.at[i];
    }
    return OPT_NONE;
}

static OptionId find_letter(const Syntax *s, char letter) {
    OptionList options = options_of(s);
    for (size_t i = 0; i < options.count; i++)
        if (letter && option_info(options.at[i])->letter == letter) return options.at[i];
    return OPT_NONE;
}

// Ends the reading without a complaint.
static bool only_print(Parser *p, const char *message) {
    p->message = message;
    p->exit_code = 0;
    return false;
}

static bool use_switch(Parser *p, Level *l, OptionId id) {
    if (!settle(p, l)) return false;
    if (id == OPT_HELP) return only_print(p, help_text(p->a, l->syntax, l->path));
    if (id == OPT_VERSION) return only_print(p, "asusdisplay " ASUSDISPLAY_VERSION "\n");
    return use_option(p, l, id, NULL);
}

// `attached` is what follows the "=" or the letter. Without it the value is the next word.
static bool use_option_with_value(Parser *p, Level *l, OptionId id, const char *attached) {
    if (!attached) return open_value(p, l, id, NULL);
    return settle(p, l) && use_option(p, l, id, attached);
}

// --name, --name=value or --name value
static bool long_option(Parser *p, Level *l, const char *word) {
    const char *equals = strchr(word, '=');
    size_t len = equals ? (size_t)(equals - word) : strlen(word);
    OptionId id = find_option(l->syntax, word, len);
    if (!id) {
        // Whatever it complains about, the unknown option is worse.
        settle(p, l);
        return reject_unknown_option(p, l, utf8_clean(p->a, (const u8 *)word, len));
    }
    if (option_info(id)->value) return use_option_with_value(p, l, id, equals ? equals + 1 : NULL);
    if (!equals) return use_switch(p, l, id);
    const char *reason = str_fmt(p->a,
                                 "unexpected value '%s' for '%s' found; no more were expected",
                                 printable(p, equals + 1), option_label(p->a, id));
    return reject(p, reason, NULL, usage_for_switch(p, l, id));
}

static bool unknown_letter(Parser *p, Level *l, const char *at) {
    char text[8] = "-";
    text[1 + utf8_put(text + 1, utf8_next(&at))] = 0;
    settle(p, l);
    return reject(p, str_fmt(p->a, "unexpected argument '%s' found", text), dashes_tip(p, l, text),
                  usage_of(p, l));
}

// One or more letters: -a, -av, -b5, -b=5, -ab 5
static bool short_options(Parser *p, Level *l, const char *letters) {
    for (const char *c = letters; *c; c++) {
        OptionId id = find_letter(l->syntax, *c);
        if (!id) return unknown_letter(p, l, c);
        if (option_info(id)->value) {
            const char *rest = c + 1;
            return use_option_with_value(p, l, id, *rest ? rest + (*rest == '=') : NULL);
        }
        if (!use_switch(p, l, id)) return false;
    }
    return true;
}

// "-5" is a value where the next argument may be negative, unless every letter is a known option.
static bool is_negative_value(const Level *l, const char *word) {
    const Syntax *s = l->syntax;
    if (l->given >= s->argument_count || !s->arguments[l->given].may_be_negative) return false;
    if (word[1] == '-') return !find_option(s, word + 2, strcspn(word + 2, "="));
    for (const char *c = word + 1; *c; c++)
        if (!find_letter(s, *c)) return true;
    return false;
}

static bool is_option(const Level *l, const char *word) {
    if (l->only_values || word[0] != '-' || !word[1]) return false;
    return str_eq(word, "--") || !is_negative_value(l, word);
}

// ---- commands and arguments

// "help profile save" shows what "profile save --help" shows.
static bool help_command(Parser *p, const Syntax *s, const char *path) {
    for (; p->next < p->count; p->next++) {
        const char *word = p->words[p->next];
        const Syntax *child = find_child(s, word);
        if (!child) {
            p->in_help = s->is_help;
            return reject(p, str_fmt(p->a, "unrecognized subcommand '%s'", printable(p, word)),
                          NULL, plain_usage(p->a, s, path));
        }
        s = child;
        path = str_fmt(p->a, "%s %s", path, child->name);
    }
    return only_print(p, help_text(p->a, s, path));
}

static bool take_word(Parser *p, Level *l, const char *word) {
    if (!l->only_values && waits_for_value(l)) {
        l->open_text = word;
        return true;
    }
    if (l->given >= l->syntax->argument_count) {
        settle(p, l);
        return reject_word(p, l, word);
    }
    l->given++;
    return open_value(p, l, OPT_NONE, word);
}

// Everything has been read: is anything missing?
static bool is_complete(Parser *p, const Level *l) {
    if (l->syntax->children && !l->used.count) {
        only_print(p, help_text(p->a, l->syntax, l->path));
        p->exit_code = 2;
        return false;
    }
    if (l->syntax->children) return reject_missing_command(p, l);
    Buf missing = {.arena = p->a};
    for (size_t i = l->settled; i < l->syntax->argument_count; i++) {
        const Argument *arg = &l->syntax->arguments[i];
        if (!arg->is_optional) buf_fmt(&missing, "\n  %s", argument_label(p->a, arg, true));
    }
    if (!missing.len) return true;
    const char *reason = str_fmt(p->a, "the following required arguments were not provided:%s",
                                 buf_str(&missing));
    return reject(p, reason, NULL, usage_with_options(p, l));
}

// Reads on from where a command was named. NULL when there is nothing to run.
static const Syntax *read_level(Parser *p, const Syntax *s, const char *path) {
    Level l = {.syntax = s, .path = path};
    while (p->next < p->count) {
        const char *word = p->words[p->next++];
        const Syntax *child = NULL;
        bool ok = true;
        if (!l.only_values && !waits_for_value(&l)) child = find_child(s, word);
        if (child && child->is_help) {
            help_command(p, s, path);
            return NULL;
        }
        if (child) {
            // What the inner command has to say goes first.
            bool settled = settle(p, &l);
            const Syntax *found = read_level(p, child, str_fmt(p->a, "%s %s", path, child->name));
            return settled ? found : NULL;
        }
        if (!is_option(&l, word))
            ok = take_word(p, &l, word);
        else if (str_eq(word, "--"))
            l.only_values = true;
        else if (word[1] == '-')
            ok = long_option(p, &l, word + 2);
        else
            ok = short_options(p, &l, word + 1);
        if (!ok) return NULL;
    }
    return settle(p, &l) && is_complete(p, &l) ? s : NULL;
}

bool args_parse(Arena *a, const char *const *words, size_t count, Command *out, int *exit_code) {
    Parser p = {.a = a, .words = words, .count = count, .next = 1};
    // Usage lines show how the program was started: "asusdisplay.exe" on Windows, or whatever
    // somebody renamed it to.
    const char *started_as = count ? path_name(words[0]) : "";
    const Syntax *command = read_level(&p, &ROOT, *started_as ? started_as : ROOT.name);
    if (command) {
        fill_command(&p, command->id, out);
        return true;
    }
    if (p.exit_code)
        err_fmt("%s", p.message);
    else
        out_puts(p.message);
    *exit_code = p.exit_code;
    return false;
}
