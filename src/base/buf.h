// Text that is put together piece by piece.
//
//   Buf b = {.arena = a};
//   buf_fmt(&b, "%d monitors", count);
//   return buf_str(&b);
#pragma once
#include "arena.h"
#include <stdarg.h>

typedef struct {
    Arena *arena;
    char *ptr;
    size_t len, cap;
} Buf;

void buf_putn(Buf *b, const void *bytes, size_t n);
void buf_puts(Buf *b, const char *s);
void buf_putc(Buf *b, char c);
void buf_fmt(Buf *b, const char *fmt, ...) PRINTF(2, 3);
void buf_vfmt(Buf *b, const char *fmt, va_list args);
// The text so far. Never NULL, and valid until more is added.
char *buf_str(Buf *b);
