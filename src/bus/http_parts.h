// What http.c hands to the system's half. Only http.c, http_linux.c and http_windows.c need it.
#pragma once
#include "http.h"
#include "base/arena.h"
#include "base/error.h"
#include "version.h"

typedef struct {
    const char *method, *text; // the address as it was given
    Url url;                   // and taken apart
    const HttpHeader *headers;
    size_t header_count;
    const char *body; // NULL for none
    u32 timeout_s;
} HttpRequest;

// Any status counts as success here. The body stays empty for HEAD and is NUL-terminated.
bool http_send(Arena *a, const HttpRequest *r, int *status, Bytes *body, Err *err);
bool http_save(const HttpRequest *r, const char *dest, ChunkFn on_chunk, void *ctx, Err *err);

#define HTTP_USER_AGENT "AsusDisplay/" ASUSDISPLAY_VERSION
enum { HTTP_CHUNK = 64 * 1024 };
