// Reads the command line.
#pragma once
#include "command.h"

// `words` is the whole command line, the program first. True when there is a command to run.
// Otherwise the help text, the version or the complaint has been printed and `exit_code` is set: 0
// for help that was asked for, 2 for a mistake.
bool args_parse(Arena *a, const char *const *words, size_t count, Command *out, int *exit_code);
