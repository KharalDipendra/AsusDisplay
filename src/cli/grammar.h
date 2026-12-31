// What the command line may look like: every command, its arguments and its options, and the help
// text made from them.
#pragma once
#include "args.h"
#include "base/arena.h"

typedef enum { VALUE_TEXT, VALUE_PATH, VALUE_U8, VALUE_U16, VALUE_U32, VALUE_REAL } ValueKind;

typedef enum {
    OPT_NONE,
    OPT_DISPLAY,
    OPT_ALL,
    OPT_FORCE,
    OPT_BUS,
    OPT_SLEEP_MULT,
    OPT_NO_CACHE,
    OPT_JSON,
    OPT_VERBOSE, // every command takes these
    OPT_HELP,
    OPT_VERSION,
    OPT_DWC,
    OPT_DOWNLOAD,
    OPT_OUT,
    OPT_CHECK, // these belong to one command each
    MAX_OPTIONS,
    FIRST_COMMON = OPT_DISPLAY,
    LAST_COMMON = OPT_VERBOSE,
} OptionId;

typedef struct {
    const char *name;  // without the dashes
    char letter;       // 0 when there is no short form
    const char *value; // name of its value; NULL for a switch
    ValueKind kind;
    const char *help;
} Option;

typedef struct {
    const char *name; // NULL ends the list
    ValueKind kind;
    const char *help;
    bool optional;
    bool may_be_negative; // "-5" is a value here, not an option
} Argument;

typedef struct Command Command;
struct Command {
    const char *name, *alias, *about;
    CommandId id;
    Argument arguments[MAX_ARGUMENTS + 1];
    OptionId own_option;
    const Command
        *children; // ends with an entry without a name; NULL when the command does something itself
};

extern const Command ROOT;
const Option *option_info(OptionId id);
size_t argument_count(const Command *c);
const Command *find_child(const Command *c,
                          const char *name); // by name or alias; NULL if there is none
// The options `c` accepts, in the order the help shows them.
size_t options_of(const Command *c, OptionId out[MAX_OPTIONS]);

const char *option_label(Arena *a, OptionId id);                          // "--bus <BUS>"
const char *argument_label(Arena *a, const Argument *arg, bool required); // "<VALUE>" or "[VALUE]"
// "asusdisplay get [OPTIONS] <FEATURE>". `path` is the command with everything in front of it.
const char *plain_usage(Arena *a, const Command *c, const char *path);
const char *help_text(Arena *a, const Command *c, const char *path);
