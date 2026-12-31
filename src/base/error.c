#include "error.h"
#include "text.h"
#include <stdarg.h>
#include <stdio.h>

bool fail(Err *err, const char *fmt, ...) {
    if (!err) return false;
    // By way of a second buffer, because an argument may be err->msg itself.
    char text[sizeof err->msg * 2];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    copy_text(err->msg, sizeof err->msg, text);
    return false;
}

bool fail_context(Err *err, const char *fmt, ...) {
    if (!err) return false;
    char context[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(context, sizeof context, fmt, args);
    va_end(args);
    return fail(err, "%s: %s", context, err->msg);
}

bool fail_system(Err *err, const char *what, int code) {
    char reason[sizeof err->msg];
    system_error_text(reason, sizeof reason, code);
    if (!what) return fail(err, "%s (os error %d)", reason, code);
    return fail(err, "%s: %s (os error %d)", what, reason, code);
}
