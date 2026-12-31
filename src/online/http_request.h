// Requests that http.c has checked, as it hands them to the system's half: http_linux.c or
// http_windows.c.
#pragma once
#include "http.h"
#include "base/arena.h"
#include "base/error.h"
#include "base/sha256.h"
#include "version.h"

typedef struct {
    int status;
    // Always followed by a NUL.
    Bytes body;
} HttpAnswer;

// Any status counts as success here.
bool http_send(Arena *a, const HttpRequest *r, HttpAnswer *out, Err *err);
// Sends one request after the other and keeps only the status of each. Stops when there is no
// answer, and says why in `err`. Returns how many were answered.
size_t http_ask_all(const HttpRequest *requests, size_t count, int *statuses, Err *err);
// Writes the body to `dest` and into `hash`, which may be NULL. A status other than 2xx is an
// error. May leave a part of the file behind.
bool http_save(const HttpRequest *r, const char *dest, Sha256 *hash, Err *err);

#define HTTP_USER_AGENT "AsusDisplay/" ASUSDISPLAY_VERSION
enum { HTTP_CHUNK = 64 * 1024 };
