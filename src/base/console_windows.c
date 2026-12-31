#include "console.h"
#include "arena.h"
#include <windows.h>

static bool write_to_console(HANDLE console, const char *bytes, size_t len) {
    Arena t = {0};
    int count = MultiByteToWideChar(CP_UTF8, 0, bytes, (int)len, NULL, 0);
    wchar_t *wide = NEW_ARRAY(&t, wchar_t, count + 1);
    MultiByteToWideChar(CP_UTF8, 0, bytes, (int)len, wide, count);
    DWORD written;
    bool ok = WriteConsoleW(console, wide, (DWORD)count, &written, NULL);
    arena_release(&t);
    return ok;
}

bool stream_write(Stream stream, const char *bytes, size_t len) {
    HANDLE h = GetStdHandle(stream == STREAM_OUT ? STD_OUTPUT_HANDLE : STD_ERROR_HANDLE);
    DWORD mode;
    if (GetConsoleMode(h, &mode)) return write_to_console(h, bytes, len);
    // A file or a pipe, which gets the UTF-8 as it is.
    while (len) {
        DWORD written;
        if (!WriteFile(h, bytes, (DWORD)len, &written, NULL) || !written) return false;
        bytes += written;
        len -= written;
    }
    return true;
}
