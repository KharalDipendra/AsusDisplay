#include "startup.h"
#include "base/console.h"

bool startup_print(const char *text) {
    out_puts(text);
    return out_flush();
}

void startup_show_failure(const char *text) {
    err_fmt("asusdisplay-gui: %s\n", text);
}

void startup_let_other_come_forward(void) {}
