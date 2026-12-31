// The command line of asusdisplay-gui.
#pragma once
#include "app.h"

typedef enum { START_APP, START_FOR_HELP, START_FOR_VERSION } StartKind;
typedef struct {
    StartKind kind;
    // For START_APP. The text is that of the command line.
    AppOptions app;
} StartOptions;

// `words` begins with the program's name. What is not known is ignored.
StartOptions options_read(const char *const *words, int count);
extern const char OPTIONS_HELP[];
