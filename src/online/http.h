// HTTP for the three things that need it: updates, firmware checks and factory colour reports.
// Windows uses WinHTTP. Linux runs curl, so TLS stays the system's job and no library is linked.
#pragma once
#include "base/arena.h"
#include "base/error.h"
#include "base/sha256.h"

typedef struct {
    const char *name, *value;
} HttpHeader;

typedef struct {
    bool https;
    u16 port;
    const char *host, *path;
} Url;

typedef enum { HTTP_HEAD, HTTP_GET, HTTP_POST } HttpMethod;

typedef struct {
    // The address as it was given.
    const char *text;
    const HttpHeader *headers;
    size_t header_count;
    // NULL for none.
    const char *body;
    // For the whole of it, from the connection to the last byte.
    u32 timeout_s;

    // http.c fills in the rest: how to ask, and the address taken apart.
    HttpMethod method;
    Url url;
} HttpRequest;

typedef enum {
    HTTP_FOUND,
    // The server was asked for every one of them, and has none.
    HTTP_NOT_THERE,
    // The server could not be asked, or had no time. Then nobody knows.
    HTTP_NO_ANSWER,
} HttpSearch;
// Which is the first of these addresses that exists. All are asked for over one connection, if they
// are on the same server. `timeout_s` is for each of them.
HttpSearch http_find(const char *const *urls, size_t count, u32 timeout_s, size_t *found, Err *err);

// The body as text, or NULL when there is no answer, its status is not 2xx or it is not UTF-8.
char *http_get(Arena *a, const char *url, const HttpHeader *headers, size_t count, u32 timeout_s,
               Err *err);
// The same for sending the request's body, which is JSON.
char *http_post_json(Arena *a, const HttpRequest *r, Err *err);
// Streams to a file, which is gone again after a failure. What is written also goes into `hash`,
// which may be NULL.
bool http_download(const char *url, const char *dest, u32 timeout_s, Sha256 *hash, Err *err);

// ---- checks made before anything is sent (for the tests as well)

bool url_parse(Arena *a, const char *text, Url *out, Err *err);
bool http_headers_valid(const HttpHeader *headers, size_t count, Err *err);
