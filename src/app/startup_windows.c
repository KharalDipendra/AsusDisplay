#include "startup.h"
#include "base/console.h"
#include "base/utf16.h"
#include <windows.h>

bool startup_print(const char *text) {
    // A program with windows has no console of its own.
    AttachConsole(ATTACH_PARENT_PROCESS);
    out_puts(text);
    return out_flush();
}

void startup_show_failure(const char *text) {
    Arena t = {0};
    err_fmt("asusdisplay-gui: %s\n", text);
    // Nobody sees what a program with windows prints.
    MessageBoxW(NULL, utf16(&t, text), L"AsusDisplay", MB_ICONERROR);
    arena_release(&t);
}

// Windows lets only a program that a person has just started come to the front, and that is this
// one. It passes the right on.
void startup_let_other_come_forward(void) {
    AllowSetForegroundWindow(ASFW_ANY);
}
