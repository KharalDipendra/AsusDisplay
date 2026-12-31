// The help text, and how commands, options and arguments are written in it and in complaints.
#pragma once
#include "grammar.h"

// "--bus <BUS>"
const char *option_label(Arena *a, OptionId id);
// "<VALUE>", or "[VALUE]" when it may be left out.
const char *argument_label(Arena *a, const Argument *arg, bool is_required);

// `path` is the command with everything in front of it: "asusdisplay profile save".
// "asusdisplay get [OPTIONS] <FEATURE>"
const char *plain_usage(Arena *a, const Syntax *s, const char *path);
const char *help_text(Arena *a, const Syntax *s, const char *path);
