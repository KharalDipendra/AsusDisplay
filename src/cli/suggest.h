// What somebody may have meant who mistyped a command or an option.
#pragma once
#include "grammar.h"

// OPT_NONE when nothing is similar.
OptionId similar_option(const Syntax *s, const char *typed);
// "a similar subcommand exists: 'list'", or NULL.
const char *similar_commands(Arena *a, const Syntax *s, const char *typed);
// Somebody may have typed the option of a command in front of it: "--chek update". `words`
// is what follows. "'update --check' exists", or NULL.
const char *option_of_later_command(Arena *a, const Syntax *s, const char *typed,
                                    const char *const *words, size_t count);
