#include "error.h"
#include "text.h"
#include <errno.h>
#include <string.h>

int system_error(void) {
    return errno;
}

void system_error_text(char *text, size_t cap, int code) {
    copy_text(text, cap, strerror(code));
}
