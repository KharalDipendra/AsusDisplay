// WinHTTP does the transfer.
#include "http_request.h"
#include "base/buf.h"
#include "base/clock.h"
#include "base/error.h"
#include "base/sha256.h"
#include "base/utf16.h"
#include <windows.h>
#include <string.h>
#include <winhttp.h>

typedef struct {
    // Keeps connections open for further requests to the same server.
    HINTERNET session;
    HINTERNET connection, request;
    // A now_ms().
    u64 deadline;
} Transfer;

static void end_request(Transfer *t) {
    if (t->request) WinHttpCloseHandle(t->request);
    if (t->connection) WinHttpCloseHandle(t->connection);
    t->request = t->connection = NULL;
}
static void end_transfer(Transfer *t) {
    end_request(t);
    if (t->session) WinHttpCloseHandle(t->session);
    t->session = NULL;
}

static const wchar_t *header_lines(Arena *a, const HttpRequest *r) {
    if (!r->header_count) return WINHTTP_NO_ADDITIONAL_HEADERS;
    Buf b = {.arena = a};
    for (size_t i = 0; i < r->header_count; i++)
        buf_fmt(&b, "%s: %s\r\n", r->headers[i].name, r->headers[i].value);
    return utf16(a, buf_str(&b));
}

static const wchar_t *method_name(HttpMethod method) {
    static const wchar_t *const NAMES[] = {
        [HTTP_HEAD] = L"HEAD", [HTTP_GET] = L"GET", [HTTP_POST] = L"POST"};
    return NAMES[method];
}

// Each step needs the handle from the one before. Returns the name of the call that failed, or
// NULL.
static const char *run_steps(Arena *a, const HttpRequest *r, Transfer *t, int *status) {
    DWORD ms = r->timeout_s * 1000;
    DWORD body_len = r->body ? (DWORD)strlen(r->body) : 0;
    t->deadline = now_ms() + ms;
    if (!t->session)
        t->session = WinHttpOpen(utf16(a, HTTP_USER_AGENT), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!t->session) return "WinHttpOpen failed";
    WinHttpSetTimeouts(t->session, (int)ms, (int)ms, (int)ms, (int)ms);
    WinHttpSetOption(t->session, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &ms, sizeof ms);
    t->connection = WinHttpConnect(t->session, utf16(a, r->url.host), r->url.port, 0);
    if (!t->connection) return "WinHttpConnect failed";
    t->request = WinHttpOpenRequest(t->connection, method_name(r->method), utf16(a, r->url.path),
                                    NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                    r->url.https ? WINHTTP_FLAG_SECURE : 0);
    if (!t->request) return "WinHttpOpenRequest failed";
    const wchar_t *headers = header_lines(a, r);
    if (!WinHttpSendRequest(t->request, headers, headers ? (DWORD)-1 : 0, (void *)r->body, body_len,
                            body_len, 0))
        return "WinHttpSendRequest failed";
    if (!WinHttpReceiveResponse(t->request, NULL)) return "WinHttpReceiveResponse failed";
    DWORD code = 0, size = sizeof code;
    WinHttpQueryHeaders(t->request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX);
    *status = (int)code;
    return NULL;
}

// Sends the request and waits for the status line. The caller ends the transfer if this succeeds.
// `t` starts as zeros, or with the session of the request before.
static bool start_transfer(const HttpRequest *r, Transfer *t, int *status, Err *err) {
    Arena a = {0};
    const char *failed = run_steps(&a, r, t, status);
    DWORD code = GetLastError();
    arena_release(&a);
    if (!failed) return true;
    end_transfer(t);
    return fail_system(err, failed, (int)code);
}

// `got` is 0 at the end of the body. The limits set above are for each step. A server that sends a
// byte now and then would never reach one, so what it takes altogether is measured here, and data
// is taken as it comes instead of waiting for a whole chunk.
static bool read_chunk(const Transfer *t, u8 *chunk, DWORD size, DWORD *got, Err *err) {
    DWORD ready = 0;
    *got = 0;
    if (now_ms() >= t->deadline) return fail(err, "the server took too long to answer");
    if (!WinHttpQueryDataAvailable(t->request, &ready))
        return fail_system(err, "WinHttpQueryDataAvailable failed", (int)GetLastError());
    if (!ready) return true;
    return WinHttpReadData(t->request, chunk, MIN(ready, size), got)
           || fail_system(err, "WinHttpReadData failed", (int)GetLastError());
}

// ---- requests

bool http_send(Arena *a, const HttpRequest *r, HttpAnswer *answer, Err *err) {
    Transfer t = {0};
    if (!start_transfer(r, &t, &answer->status, err)) return false;
    Buf out = {.arena = a};
    u8 chunk[16 * 1024];
    DWORD n = 0;
    bool ok;
    while ((ok = read_chunk(&t, chunk, sizeof chunk, &n, err)) && n)
        buf_putn(&out, chunk, n);
    end_transfer(&t);
    answer->body = (Bytes){(u8 *)buf_str(&out), out.len};
    return ok;
}

size_t http_ask_all(const HttpRequest *requests, size_t count, int *statuses, Err *err) {
    Transfer t = {0};
    size_t answered = 0;
    while (answered < count && start_transfer(&requests[answered], &t, &statuses[answered], err)) {
        // Only a request that was read to its end leaves the connection to the next.
        u8 none;
        DWORD got;
        WinHttpReadData(t.request, &none, sizeof none, &got);
        end_request(&t);
        answered++;
    }
    end_transfer(&t);
    return answered;
}

typedef struct {
    const char *dest;
    HANDLE file;
    Sha256 *hash;
} Sink;

static bool copy_stream(const Transfer *from, const Sink *to, Err *err) {
    u8 chunk[HTTP_CHUNK];
    for (;;) {
        DWORD n, written;
        if (!read_chunk(from, chunk, sizeof chunk, &n, err)) return false;
        if (!n) return true;
        if (!WriteFile(to->file, chunk, n, &written, NULL))
            return fail_system(err, to->dest, (int)GetLastError());
        if (to->hash) sha256_add(to->hash, chunk, n);
    }
}

static bool save_body(const Transfer *from, const char *dest, Sha256 *hash, Err *err) {
    Arena a = {0};
    HANDLE file = CreateFileW(utf16(&a, dest), GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD code = GetLastError();
    arena_release(&a);
    if (file == INVALID_HANDLE_VALUE) return fail_system(err, dest, (int)code);
    bool ok = copy_stream(from, &(Sink){dest, file, hash}, err);
    CloseHandle(file);
    return ok;
}

bool http_save(const HttpRequest *r, const char *dest, Sha256 *hash, Err *err) {
    Transfer t = {0};
    int status = 0;
    if (!start_transfer(r, &t, &status, err)) return false;
    bool ok = status >= 200 && status < 300 ? save_body(&t, dest, hash, err)
                                            : fail(err, "HTTP %d downloading %s", status, r->text);
    end_transfer(&t);
    return ok;
}
