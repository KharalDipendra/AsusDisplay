// Shared by the files that read the command line: args.c takes the words apart, values.c checks
// what was given and makes a Command of it, complaints.c says what is wrong. Answers, complaints
// and tips are worded like those of version 1.2, so scripts that look at them keep working.
#pragma once
#include "grammar.h"

// What was given for an option or an argument.
typedef struct {
    bool is_given;
    const char *text;
    // For the kinds that are a number.
    u32 number;
    double real;
} Value;

typedef struct {
    Arena *a;
    const char *const *words;
    size_t count, next;
    Value arguments[MAX_ARGUMENTS], options[OPTION_COUNT];

    // What to print when there is nothing to run. A later one replaces an earlier one.
    const char *message;
    int exit_code;
    // The help command itself takes no --help.
    bool in_help;
} Parser;

// One command on the way down: "asusdisplay" first, then "profile", then "save". Each takes its own
// set of options.
typedef struct {
    const Syntax *syntax;
    // "asusdisplay profile"
    const char *path;
    OptionList used;
    // Arguments seen, and those of them that were checked and stored.
    size_t given, settled;
    // After "--".
    bool only_values;
    // The newest value is checked when the next word arrives, so that a misspelled option is
    // reported before a bad value.
    bool is_open;
    // OPT_NONE when it is an argument.
    OptionId open_option;
    // NULL while the option still waits for its value.
    const char *open_text;
} Level;

// ---- values.c

// Checks the text against the kind and stores what it says. `label` is for the complaint.
bool read_value(Parser *p, const Level *l, ValueKind kind, const char *label, const char *text,
                Value *out);
// Everything has been given and is right.
void fill_command(const Parser *p, CommandId id, Command *out);

// ---- complaints.c. All that return bool return false

// `tip` and `usage` may be NULL.
bool reject(Parser *p, const char *reason, const char *tip, const char *usage);
bool reject_missing_value(Parser *p, const char *label);
bool reject_unknown_option(Parser *p, Level *l, const char *name);
// A word where none belongs, or one that is no command.
bool reject_word(Parser *p, const Level *l, const char *word);
bool reject_missing_command(Parser *p, const Level *l);

const char *usage_of(Parser *p, const Level *l);
// Names the options that were used instead of saying [OPTIONS].
const char *usage_with_options(Parser *p, const Level *l);
// For a switch that was given a value: "--json=1".
const char *usage_for_switch(Parser *p, const Level *l, OptionId culprit);
// How to pass a word that looks like an option, or NULL when the command takes no arguments.
const char *dashes_tip(Parser *p, const Level *l, const char *word);
// Without bytes that are no UTF-8.
const char *printable(Parser *p, const char *text);
