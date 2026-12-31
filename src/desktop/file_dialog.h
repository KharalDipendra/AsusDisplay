// The system's file dialog. The app goes on while it is open. EV_DIALOG tells that the person is
// done with it.
#pragma once
#include "base/types.h"

typedef enum { DIALOG_OPEN_FILE, DIALOG_SAVE_FILE, DIALOG_OPEN_FOLDER } DialogKind;
typedef struct {
    DialogKind kind;
    const char *title;
    // To suggest for a new file, or NULL.
    const char *name;
    // The only extension to show, without the dot, or NULL.
    const char *filter;
} DialogOptions;

// False, and nothing happens, while another one is open.
bool dialog_open(const DialogOptions *o);
// What was chosen, until the next dialog_open(). NULL when it was cancelled.
const char *dialog_path(void);
