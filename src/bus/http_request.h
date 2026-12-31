// One checked request, as http.c hands it to the system's half: http_linux.c or http_windows.c.
#pragma once
#include "http.h"
#include "base/arena.h"
#include "base/error.h"
#include "base/sha256.h"
#include "version.h"

typedef enum { HTTP_HEAD, HTTP_GET, HTTP_POST } HttpMethod;

typedef struct {
    HttpMethod method;
    const char *text; // the address as it was given
    Url url;          // and taken apart
    const HttpHeader *headers;
    size_t header_count;
    const char *body; // NULL for none
    u32 timeout_s;
} HttpRequest;

typedef struct {
    int status;
    Bytes body; // always followed by a NUL; empty for HEAD
} HttpAnswer;

// Any status counts as success here.
bool http_send(Arena *a, const HttpRequest *r, HttpAnswer *out, Err *err);
// Writes the body to `dest` and into `hash`, which may be NULL. A status other than 2xx is an
// error. May leave a part of the file behind.
bool http_save(const HttpRequest *r, const char *dest, Sha256 *hash, Err *err);

#define HTTP_USER_AGENT "AsusDisplay/" ASUSDISPLAY_VERSION
enum { HTTP_CHUNK = 64 * 1024 };
