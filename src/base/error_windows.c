#include "error.h"
#include "text.h"
#include "utf16.h"
#include <windows.h>
#include <stdio.h>

int system_error(void) {
    return (int)GetLastError();
}

void system_error_text(char *text, size_t cap, int code) {
    wchar_t wide[512];
    DWORD len = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL,
                               (DWORD)code, 0, wide, COUNT(wide), NULL);
    // Windows ends its messages with a line break.
    while (len && wide[len - 1] <= ' ')
        len--;
    if (!len) {
        snprintf(text, cap, "error 0x%08X", (unsigned)code);
        return;
    }
    Arena t = {0};
    copy_text(text, cap, utf8_from16n(&t, wide, len));
    arena_release(&t);
}
