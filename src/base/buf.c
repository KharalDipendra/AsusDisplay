#include "buf.h"
#include <stdio.h>
#include <string.h>

// Makes room for this many more bytes and the NUL behind them.
static void reserve(Buf *b, size_t extra) {
    if (b->cap - b->len > extra) return;
    size_t cap = MAX(b->cap * 2, b->len + extra + 1);
    cap = MAX(cap, (size_t)64);
    char *bigger = arena_alloc(b->arena, cap);
    if (b->len) memcpy(bigger, b->ptr, b->len);
    b->ptr = bigger;
    b->cap = cap;
}

void buf_putn(Buf *b, const void *bytes, size_t n) {
    reserve(b, n);
    memcpy(b->ptr + b->len, bytes, n);
    b->len += n;
    b->ptr[b->len] = 0;
}

void buf_puts(Buf *b, const char *s) {
    buf_putn(b, s, strlen(s));
}

void buf_putc(Buf *b, char c) {
    buf_putn(b, &c, 1);
}

void buf_vfmt(Buf *b, const char *fmt, va_list args) {
    va_list again;
    va_copy(again, args);
    // Most texts are short, so they are formatted once, here.
    char small[256];
    int n = vsnprintf(small, sizeof small, fmt, args);
    if (n >= (int)sizeof small) {
        reserve(b, (size_t)n);
        vsnprintf(b->ptr + b->len, (size_t)n + 1, fmt, again);
        b->len += (size_t)n;
    } else if (n > 0) {
        buf_putn(b, small, (size_t)n);
    }
    va_end(again);
}

void buf_fmt(Buf *b, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    buf_vfmt(b, fmt, args);
    va_end(args);
}

char *buf_str(Buf *b) {
    if (!b->ptr) reserve(b, 0);
    // Whoever uses a Buf again sets `len` back to 0 and nothing else.
    b->ptr[b->len] = 0;
    return b->ptr;
}
