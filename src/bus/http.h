// HTTP for the three things that need it: updates, firmware checks and factory colour reports.
// Windows uses WinHTTP. Linux runs curl, so TLS stays the system's job and no library is linked.
#pragma once
#include "base/arena.h"
#include "base/error.h"

typedef struct {
    const char *name, *value;
} HttpHeader;
typedef struct {
    bool https;
    u16 port;
    const char *host, *path;
} Url;

bool url_parse(Arena *a, const char *text, Url *out, Err *err);
bool http_headers_valid(const HttpHeader *headers, size_t count, Err *err);

bool http_exists(const char *url, u32 timeout_s); // HEAD answers 200
char *http_get(Arena *a, const char *url, const HttpHeader *headers, size_t count, u32 timeout_s,
               Err *err);
char *http_post_json(Arena *a, const char *url, const char *body, const HttpHeader *headers,
                     size_t count, u32 timeout_s, Err *err);
// Streams to a file. `on_chunk` sees every piece as it is written; it may be NULL.
typedef void (*ChunkFn)(void *ctx, const u8 *data, size_t len);
bool http_download(const char *url, const char *dest, u32 timeout_s, ChunkFn on_chunk, void *ctx,
                   Err *err);
