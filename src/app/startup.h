// What a program with a window has to do before the window is there, where the systems differ.
#pragma once
#include "base/types.h"

// Prints it to where the program was started from. False when nobody reads it.
bool startup_print(const char *text);
void startup_show_failure(const char *text);
// The app that runs already may put its window in front of the others.
void startup_let_other_come_forward(void);
