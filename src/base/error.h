// Why something failed: one sentence, shown to the user as it is.
#pragma once
#include "types.h"

typedef struct {
    char msg[512];
} Err;

// Writes the sentence and returns false, so a failing path reads `return fail(err, "...")`.
// `err` may be NULL when nobody wants to know, here and everywhere else.
bool fail(Err *err, const char *fmt, ...) PRINTF(2, 3);

// Puts "context: " in front of the sentence already in `err`.
bool fail_context(Err *err, const char *fmt, ...) PRINTF(2, 3);

// "what: No such file or directory (os error 2)", from a code of the operating system.
// `what` may be NULL.
bool fail_system(Err *err, const char *what, int code);

// The code of the system call that has just failed: errno, or GetLastError() on Windows.
int system_error(void);

// The system's own words for such a code.
void system_error_text(char *text, size_t cap, int code);
