// curl does the transfer. Its output comes through a pipe. The request's headers and body and
// curl's error messages travel in memory files, so neither side can block the other. The headers
// are not among the arguments because every user of the computer can read those, and a key may be
// in them.
#include "http_request.h"
#include "base/buf.h"
#include "base/error.h"
#include "base/fd.h"
#include "base/sha256.h"
#include "base/str_list.h"
#include "base/text.h"
#include "base/utf8.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

typedef struct {
    pid_t pid;
    int out, messages;
} Curl;

static ssize_t read_some(int fd, u8 *data, size_t len) {
    ssize_t n;
    do
        n = read(fd, data, len);
    while (n < 0 && errno == EINTR);
    return n;
}

// ---- the curl process

// A file that holds this text and nothing else. -1 on error.
static int memory_file(const char *text) {
    int fd = memfd_create("curl", MFD_CLOEXEC);
    if (fd >= 0 && write_fd(fd, text, strlen(text)) && lseek(fd, 0, SEEK_SET) == 0) return fd;
    if (fd >= 0) close(fd);
    return -1;
}

// What curl finds open, by the number it has there. HEADERS stays -1 when there are none.
enum { INPUT, OUTPUT, MESSAGES, HEADERS, CURL_FILES };
#define HEADERS_ARGUMENT "@/dev/fd/3"

// Runs curl with these files and none of our signal settings. Returns an error code, 0 for success.
static int spawn(pid_t *pid, const StrList *args, const int files[CURL_FILES]) {
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    sigset_t none, pipe_only;
    sigemptyset(&none);
    sigemptyset(&pipe_only);
    sigaddset(&pipe_only, SIGPIPE);
    posix_spawn_file_actions_init(&actions);
    for (int i = 0; i < CURL_FILES; i++)
        if (files[i] >= 0) posix_spawn_file_actions_adddup2(&actions, files[i], i);
    posix_spawnattr_init(&attr);
    posix_spawnattr_setsigmask(&attr, &none);
    posix_spawnattr_setsigdefault(&attr, &pipe_only);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    int code = posix_spawnp(pid, args->at[0], &actions, &attr, (char *const *)args->at, environ);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&actions);
    return code;
}

static void close_if_open(int fd) {
    if (fd >= 0) close(fd);
}

// `headers` and `body` are NULL when there are none.
static bool curl_start(Curl *c, const StrList *args, const char *headers, const char *body,
                       Err *err) {
    int files[CURL_FILES] = {-1, -1, -1, -1}, pipe_fd[2] = {-1, -1};
    files[INPUT] = body ? memory_file(body) : open("/dev/null", O_RDONLY | O_CLOEXEC);
    files[MESSAGES] = memory_file("");
    if (headers) files[HEADERS] = memory_file(headers);
    bool ready = files[INPUT] >= 0 && files[MESSAGES] >= 0 && (!headers || files[HEADERS] >= 0)
                 && pipe2(pipe_fd, O_CLOEXEC) == 0;
    int code = ready ? 0 : errno;
    files[OUTPUT] = pipe_fd[1];
    if (ready) code = spawn(&c->pid, args, files);
    close_if_open(files[INPUT]);
    close_if_open(files[OUTPUT]);
    close_if_open(files[HEADERS]);
    c->out = pipe_fd[0];
    c->messages = files[MESSAGES];
    if (!code) return true;
    close_if_open(c->out);
    close_if_open(c->messages);
    return fail_system(err, "failed to run curl", code);
}

// All that it prints.
static Buf curl_output(Arena *a, const Curl *c) {
    Buf out = {.arena = a};
    u8 chunk[16 * 1024];
    for (ssize_t n; (n = read_some(c->out, chunk, sizeof chunk)) > 0;)
        buf_putn(&out, chunk, (size_t)n);
    return out;
}

// Waits for curl to end. Returns whether it succeeded, and what it had to say.
static bool curl_finish(Arena *a, Curl *c, char **message) {
    int status = 0;
    close(c->out);
    while (waitpid(c->pid, &status, 0) < 0 && errno == EINTR) {
    }
    u8 text[1024];
    ssize_t n = pread(c->messages, text, sizeof text, 0);
    close(c->messages);
    *message = str_trim(a, utf8_clean(a, text, n > 0 ? (size_t)n : 0));
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static StrList common_args(Arena *a, const HttpRequest *r) {
    StrList args = {.arena = a};
    const char *const fixed[] = {
        "curl", "-sS", "-L", "-A", HTTP_USER_AGENT, "--max-time", str_fmt(a, "%u", r->timeout_s)};
    for (size_t i = 0; i < COUNT(fixed); i++)
        list_push(&args, fixed[i]);
    // A server must not send us on to an address that anybody on the way can change.
    if (r->url.https) {
        list_push(&args, "--proto-redir");
        list_push(&args, "=https");
    }
    return args;
}
static void push_addresses(StrList *args, const HttpRequest *requests, size_t count) {
    list_push(args, "--");
    for (size_t i = 0; i < count; i++)
        list_push(args, requests[i].text);
    list_push(args, NULL);
}

// The reason in curl's own words, if it gave any.
static bool curl_failed(Err *err, const char *message, const char *otherwise, const char *url) {
    return *message ? fail(err, "%s", message) : fail(err, "%s %s", otherwise, url);
}

// ---- requests

// --write-out puts the status behind the body, always as three digits.
enum { STATUS_LEN = 3 };

static const char *header_lines(Arena *a, const HttpRequest *r) {
    if (!r->header_count) return NULL;
    Buf lines = {.arena = a};
    for (size_t i = 0; i < r->header_count; i++)
        buf_fmt(&lines, "%s: %s\n", r->headers[i].name, r->headers[i].value);
    return buf_str(&lines);
}

static StrList send_args(Arena *a, const HttpRequest *r) {
    StrList args = common_args(a, r);
    list_push(&args, "-X");
    list_push(&args, r->method == HTTP_POST ? "POST" : "GET");
    if (r->header_count) {
        list_push(&args, "-H");
        list_push(&args, HEADERS_ARGUMENT);
    }
    list_push(&args, "-w");
    list_push(&args, "%{http_code}");
    if (r->body) {
        list_push(&args, "--data-binary");
        list_push(&args, "@-");
    }
    push_addresses(&args, r, 1);
    return args;
}

bool http_send(Arena *a, const HttpRequest *r, HttpAnswer *answer, Err *err) {
    StrList args = send_args(a, r);
    Curl c;
    if (!curl_start(&c, &args, header_lines(a, r), r->body, err)) return false;
    Buf out = curl_output(a, &c);
    char *message;
    bool ok = curl_finish(a, &c, &message);
    // A status alone proves nothing: curl prints 000 without a connection, and the body may have
    // been cut short.
    if (!ok) return curl_failed(err, message, "curl failed for", r->text);
    if (out.len < STATUS_LEN) return fail(err, "missing status marker from curl");
    size_t body_len = out.len - STATUS_LEN;
    answer->status = atoi(out.ptr + body_len);
    out.ptr[body_len] = 0;
    answer->body = (Bytes){(u8 *)out.ptr, body_len};
    return true;
}

static StrList ask_args(Arena *a, const HttpRequest *requests, size_t count) {
    StrList args = common_args(a, requests);
    list_push(&args, "-I");
    list_push(&args, "--fail-early");
    list_push(&args, "-w");
    list_push(&args, "%{http_code}\n");
    // Each address needs one of its own.
    for (size_t i = 0; i < count; i++) {
        list_push(&args, "-o");
        list_push(&args, "/dev/null");
    }
    push_addresses(&args, requests, count);
    return args;
}

size_t http_ask_all(const HttpRequest *requests, size_t count, int *statuses, Err *err) {
    Arena t = {0};
    StrList args = ask_args(&t, requests, count);
    Curl c;
    size_t answered = 0;
    if (curl_start(&c, &args, NULL, NULL, err)) {
        Buf out = curl_output(&t, &c);
        char *message;
        curl_finish(&t, &c, &message);
        // It prints 000 for the one it had no answer to.
        for (const char *line = buf_str(&out); answered < count; line += STATUS_LEN + 1) {
            int status = strlen(line) > STATUS_LEN ? atoi(line) : 0;
            if (!status) break;
            statuses[answered++] = status;
        }
        if (answered < count) curl_failed(err, message, "curl failed for", requests[answered].text);
    }
    arena_release(&t);
    return answered;
}

typedef struct {
    const char *dest;
    int file;
    Sha256 *hash;
} Sink;

static bool copy_stream(int from, const Sink *to, Err *err) {
    u8 chunk[HTTP_CHUNK];
    for (;;) {
        ssize_t n = read_some(from, chunk, sizeof chunk);
        if (n < 0) return fail_system(err, "curl read", errno);
        if (n == 0) return true;
        if (!write_fd(to->file, chunk, (size_t)n)) return fail_system(err, to->dest, errno);
        if (to->hash) sha256_add(to->hash, chunk, (size_t)n);
    }
}

static bool run_download(Arena *a, const HttpRequest *r, const Sink *to, Err *err) {
    StrList args = common_args(a, r);
    list_push(&args, "-f");
    push_addresses(&args, r, 1);
    Curl c;
    if (!curl_start(&c, &args, NULL, NULL, err)) return false;
    bool copied = copy_stream(c.out, to, err);
    if (!copied) kill(c.pid, SIGKILL); // it may be waiting for a slow server
    char *message;
    bool ok = curl_finish(a, &c, &message);
    if (!copied || ok) return copied;
    return curl_failed(err, message, "curl failed downloading", r->text);
}

bool http_save(const HttpRequest *r, const char *dest, Sha256 *hash, Err *err) {
    int file = open(dest, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (file < 0) return fail_system(err, dest, errno);
    Arena a = {0};
    bool ok = run_download(&a, r, &(Sink){dest, file, hash}, err);
    arena_release(&a);
    if (close(file) && ok) ok = fail_system(err, dest, errno); // a full disk can show up only here
    return ok;
}
