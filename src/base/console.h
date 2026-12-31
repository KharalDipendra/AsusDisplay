// What the program prints: stdout, which is buffered, and stderr, which is not.
//
// UTF-8 goes in. A Windows console, which would show it wrong, gets UTF-16. Not safe to use from
// several threads at once.
#pragma once
#include "types.h"

void out_puts(const char *s);
void out_fmt(const char *fmt, ...) PRINTF(1, 2);
// Prints what the buffer holds. False once nobody reads stdout any more.
bool out_flush(void);
// Flushes stdout first, so that both appear in the order they were written.
void err_fmt(const char *fmt, ...) PRINTF(1, 2);

// Past the buffer, straight to the system. The numbers are those of the file descriptors.
typedef enum { STREAM_OUT = 1, STREAM_ERR = 2 } Stream;
bool stream_write(Stream stream, const char *bytes, size_t len);
