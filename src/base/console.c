#include "console.h"
#include "buf.h"
#include "utf8.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// What waits to be written to stdout. At file scope because a process has only one stdout.
static struct {
    char data[64 * 1024];
    size_t len;
    bool closed;
} g_stdout;

bool out_flush(void) {
    if (g_stdout.len && !g_stdout.closed)
        g_stdout.closed = !stream_write(STREAM_OUT, g_stdout.data, g_stdout.len);
    g_stdout.len = 0;
    return !g_stdout.closed;
}

void out_puts(const char *s) {
    size_t left = strlen(s);
    while (left) {
        size_t part = MIN(left, sizeof g_stdout.data - g_stdout.len);
        // Each flush is converted on its own for a Windows console, so it must hold whole
        // characters.
        if (part < left) part = utf8_cut(s, part);
        memcpy(g_stdout.data + g_stdout.len, s, part);
        g_stdout.len += part;
        s += part;
        left -= part;
        if (left) out_flush();
    }
}

void out_fmt(const char *fmt, ...) {
    va_list args, again;
    va_start(args, fmt);
    va_copy(again, args);
    size_t room = sizeof g_stdout.data - g_stdout.len;
    int n = vsnprintf(g_stdout.data + g_stdout.len, room, fmt, args);
    if (n >= 0 && (size_t)n < room) {
        g_stdout.len += (size_t)n;
    } else {
        Arena t = {0};
        Buf text = {.arena = &t};
        buf_vfmt(&text, fmt, again);
        out_puts(buf_str(&text));
        arena_release(&t);
    }
    va_end(again);
    va_end(args);
}

void err_fmt(const char *fmt, ...) {
    Arena t = {0};
    Buf text = {.arena = &t};
    va_list args;
    va_start(args, fmt);
    buf_vfmt(&text, fmt, args);
    va_end(args);
    out_flush();
    stream_write(STREAM_ERR, buf_str(&text), text.len);
    arena_release(&t);
}
