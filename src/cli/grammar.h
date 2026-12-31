// What a command line may look like: every command with its arguments and options, as tables.
// help.c makes the help text from them, args.c reads a command line by them.
#pragma once
#include "command.h"

// ---- options

typedef enum { VALUE_TEXT, VALUE_PATH, VALUE_U8, VALUE_U16, VALUE_U32, VALUE_REAL } ValueKind;

typedef enum {
    OPT_NONE,
    // Every command takes these.
    OPT_DISPLAY,
    OPT_ALL,
    OPT_FORCE,
    OPT_BUS,
    OPT_SLEEP_MULT,
    OPT_NO_CACHE,
    OPT_JSON,
    OPT_VERBOSE,
    OPT_HELP,
    // Only without a command.
    OPT_VERSION,
    // Each of these belongs to one command.
    OPT_DWC,
    OPT_DOWNLOAD,
    OPT_OUT,
    OPT_CHECK,
    OPTION_COUNT,

    // Those that end up in the Command, unlike help.
    FIRST_COMMON = OPT_DISPLAY,
    LAST_COMMON = OPT_VERBOSE,
} OptionId;

typedef struct {
    // Without the dashes.
    const char *name;
    // 0 when there is no short form.
    char letter;
    // The name of its value. NULL for a switch.
    const char *value;
    ValueKind kind;
    const char *help;
} Option;
const Option *option_info(OptionId id);

// Options in an order that matters, each once.
typedef struct {
    OptionId at[OPTION_COUNT];
    size_t count;
} OptionList;
bool options_have(const OptionList *list, OptionId id);
void options_add(OptionList *list, OptionId id);
void options_remove(OptionList *list, OptionId id);

// ---- commands

// No command takes more.
enum { MAX_ARGUMENTS = 4 };

typedef struct {
    const char *name;
    ValueKind kind;
    const char *help;
    bool is_optional;
    // "-5" is a value here, not an option.
    bool may_be_negative;
} Argument;

typedef struct Syntax Syntax;
struct Syntax {
    // `alias` may be NULL.
    const char *name, *alias, *about;
    CommandId id;
    const Argument *arguments;
    size_t argument_count;
    // Besides those that every command takes.
    OptionId own_option;
    // Of a group of commands, up to one without a name. NULL for a command.
    const Syntax *children;
    // "help", which every group has.
    bool is_help;
};

// "asusdisplay" itself, with all commands in it.
extern const Syntax ROOT;

// By name or alias. NULL when there is none.
const Syntax *find_child(const Syntax *s, const char *name);
// In the order of the help text.
OptionList options_of(const Syntax *s);
