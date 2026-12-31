// Text on the clipboard. Windows wants it in UTF-16 with \r\n at the end of a line.
#include "windows_desktop.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/utf16.h"
#include "desktop/clipboard.h"
#include <string.h>

// Another program may be using the clipboard right now, mostly for a few milliseconds.
static bool open_clipboard(void) {
    enum { TRIES = 20, PAUSE_MS = 10 };
    for (int i = 0; i < TRIES; i++) {
        if (OpenClipboard(desktop.window_thread.helper)) return true;
        sleep_ms(PAUSE_MS);
    }
    return false;
}

// ---- reading

typedef struct {
    Arena *arena;
    char *text;
} ReadJob;

static void unix_line_ends(char *text) {
    char *to = text;
    for (const char *from = text; *from; from++)
        if (from[0] != '\r' || from[1] != '\n') *to++ = *from;
    *to = 0;
}

static void read_job(void *job) {
    ReadJob *j = job;
    if (!open_clipboard()) return;
    HANDLE memory = GetClipboardData(CF_UNICODETEXT);
    const wchar_t *text = memory ? GlobalLock(memory) : NULL;
    if (text) {
        size_t length = wcsnlen(text, GlobalSize(memory) / sizeof *text);
        j->text = utf8_from16n(j->arena, text, length);
        unix_line_ends(j->text);
        GlobalUnlock(memory);
    }
    CloseClipboard();
}

char *clipboard_get(Arena *a) {
    ReadJob j = {.arena = a};
    run_on_window_thread(read_job, &j);
    return j.text;
}

// ---- writing

static HGLOBAL copy_to_global(const wchar_t *text) {
    size_t bytes = (wcslen(text) + 1) * sizeof *text;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void *to = memory ? GlobalLock(memory) : NULL;
    if (!to) {
        if (memory) GlobalFree(memory);
        return NULL;
    }
    memcpy(to, text, bytes);
    GlobalUnlock(memory);
    return memory;
}

static void write_job(void *text) {
    HGLOBAL memory = copy_to_global(text);
    if (!memory) return;
    bool given = false; // the clipboard then owns the memory
    if (open_clipboard()) {
        EmptyClipboard();
        given = SetClipboardData(CF_UNICODETEXT, memory) != NULL;
        CloseClipboard();
    }
    if (!given) GlobalFree(memory);
}

void clipboard_set(const char *text) {
    Arena a = {0};
    Buf lines = {.arena = &a};
    for (const char *c = text; *c; c++) {
        bool bare_line_end = *c == '\n' && (c == text || c[-1] != '\r');
        if (bare_line_end) buf_putc(&lines, '\r');
        buf_putc(&lines, *c);
    }
    run_on_window_thread(write_job, utf16(&a, buf_str(&lines)));
    arena_release(&a);
}
