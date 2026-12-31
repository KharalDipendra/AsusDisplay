// curl does the transfer. Its output comes through a pipe; the request body and its error messages travel in memory files, so neither
// side can block the other.
#include "http_parts.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

typedef struct { pid_t pid; int out, messages; } Curl;

static bool errno_fail(const char *what, int code, Err *err) { return fail(err, "%s: %s (os error %d)", what, strerror(code), code); }

static bool write_all(int fd, const u8 *data, size_t len) {
    while (len) {
        ssize_t n = write(fd, data, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        data += n;
        len -= (size_t)n;
    }
    return true;
}
static ssize_t read_some(int fd, u8 *data, size_t len) {
    ssize_t n;
    do n = read(fd, data, len); while (n < 0 && errno == EINTR);
    return n;
}

// ---------------------------------------------------------------- the curl process

static int body_file(const char *body) {
    if (!body) return open("/dev/null", O_RDONLY | O_CLOEXEC);
    int fd = memfd_create("body", MFD_CLOEXEC);
    if (fd >= 0 && write_all(fd, (const u8 *)body, strlen(body)) && lseek(fd, 0, SEEK_SET) == 0) return fd;
    if (fd >= 0) close(fd);
    return -1;
}

static int spawn(pid_t *pid, const StrList *args, int in, int out, int messages) {
    posix_spawn_file_actions_t files;
    posix_spawnattr_t attr;
    sigset_t none, pipe_only;
    sigemptyset(&none);
    sigemptyset(&pipe_only);
    sigaddset(&pipe_only, SIGPIPE);
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_adddup2(&files, in, 0);
    posix_spawn_file_actions_adddup2(&files, out, 1);
    posix_spawn_file_actions_adddup2(&files, messages, 2);
    posix_spawnattr_init(&attr);
    posix_spawnattr_setsigmask(&attr, &none);
    posix_spawnattr_setsigdefault(&attr, &pipe_only);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    int code = posix_spawnp(pid, args->at[0], &files, &attr, (char *const *)args->at, environ);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&files);
    return code;
}

static bool curl_start(Curl *c, const StrList *args, const char *body, Err *err) {
    int in = body_file(body);
    if (in < 0) return errno_fail("curl stdin", errno, err);
    int pipe_fd[2] = {-1, -1}, code = 0;
    c->messages = memfd_create("messages", MFD_CLOEXEC);
    if (c->messages < 0 || pipe2(pipe_fd, O_CLOEXEC)) code = errno;
    if (!code) code = spawn(&c->pid, args, in, pipe_fd[1], c->messages);
    close(in);
    if (pipe_fd[1] >= 0) close(pipe_fd[1]);
    c->out = pipe_fd[0];
    if (!code) return true;
    if (c->out >= 0) close(c->out);
    if (c->messages >= 0) close(c->messages);
    return errno_fail("failed to run curl", code, err);
}

// Waits for curl to end. Returns whether it succeeded, and what it had to say.
static bool curl_finish(Arena *a, Curl *c, char **message) {
    int status = 0;
    close(c->out);
    while (waitpid(c->pid, &status, 0) < 0 && errno == EINTR) {}
    u8 text[1024];
    ssize_t n = pread(c->messages, text, sizeof text, 0);
    close(c->messages);
    *message = str_trim(a, utf8_clean(a, text, n > 0 ? (size_t)n : 0));
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static StrList common_args(Arena *a, const HttpRequest *r) {
    StrList args = {.arena = a};
    const char *const fixed[] = {"curl", "-sS", "-L", "-A", HTTP_USER_AGENT, "--max-time", str_fmt(a, "%u", r->timeout_s)};
    for (size_t i = 0; i < COUNT(fixed); i++) list_push(&args, fixed[i]);
    if (str_starts(r->text, "https://")) {  // a server must not send us on to an address anybody on the way can change
        list_push(&args, "--proto-redir");
        list_push(&args, "=https");
    }
    return args;
}
static void push_address(StrList *args, const HttpRequest *r) {
    list_push(args, "--");
    list_push(args, r->text);
    list_push(args, NULL);
}

// ---------------------------------------------------------------- requests

enum { STATUS_LEN = 3 };  // --write-out puts the status behind the body, always as three digits

bool http_send(Arena *a, const HttpRequest *r, int *status, Bytes *body, Err *err) {
    bool head = str_eq(r->method, "HEAD");
    StrList args = common_args(a, r);
    if (head) list_push(&args, "-I");
    else { list_push(&args, "-X"); list_push(&args, r->method); }
    for (size_t i = 0; i < r->header_count; i++) {
        list_push(&args, "-H");
        list_push(&args, str_fmt(a, "%s: %s", r->headers[i].name, r->headers[i].value));
    }
    list_push(&args, "-w");
    list_push(&args, "%{http_code}");
    if (r->body) { list_push(&args, "--data-binary"); list_push(&args, "@-"); }
    push_address(&args, r);

    Curl c;
    if (!curl_start(&c, &args, r->body, err)) return false;
    Buf out = {.arena = a};
    u8 chunk[16 * 1024];
    for (ssize_t n; (n = read_some(c.out, chunk, sizeof chunk)) > 0;) buf_putn(&out, chunk, (size_t)n);
    char *message;
    bool ok = curl_finish(a, &c, &message);
    if (!ok && !out.len) return fail(err, "%s", message);
    if (out.len < STATUS_LEN) return fail(err, "missing status marker from curl");
    char *digits = out.ptr + out.len - STATUS_LEN;
    *status = atoi(digits);
    *digits = 0;
    if (head) *out.ptr = 0;
    *body = (Bytes){(u8 *)out.ptr, head ? 0 : out.len - STATUS_LEN};
    return true;
}

typedef struct { ChunkFn on_chunk; void *ctx; const char *dest; int file; u64 size; } Sink;

static bool copy_stream(int from, Sink *s, Err *err) {
    u8 chunk[HTTP_CHUNK];
    for (;;) {
        ssize_t n = read_some(from, chunk, sizeof chunk);
        if (n < 0) return errno_fail("curl read", errno, err);
        if (n == 0) return true;
        if (!write_all(s->file, chunk, (size_t)n)) return errno_fail(s->dest, errno, err);
        if (s->on_chunk) s->on_chunk(s->ctx, chunk, (size_t)n);
        s->size += (u64)n;
    }
}

static bool run_download(Arena *a, const HttpRequest *r, Sink *s, Err *err) {
    StrList args = common_args(a, r);
    list_push(&args, "-f");
    push_address(&args, r);
    Curl c;
    if (!curl_start(&c, &args, NULL, err)) return false;
    bool copied = copy_stream(c.out, s, err);
    if (!copied) kill(c.pid, SIGKILL);  // it may be waiting for a slow server
    char *message;
    bool ok = curl_finish(a, &c, &message);
    if (!copied || ok) return copied;
    return *message ? fail(err, "%s", message) : fail(err, "curl failed downloading %s", r->text);
}

bool http_save(const HttpRequest *r, const char *dest, ChunkFn on_chunk, void *ctx, u64 *size, Err *err) {
    Sink s = {on_chunk, ctx, dest, open(dest, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666), 0};
    if (s.file < 0) return errno_fail(dest, errno, err);
    Arena a = {0};
    bool ok = run_download(&a, r, &s, err);
    arena_release(&a);
    if (close(s.file) && ok) ok = errno_fail(dest, errno, err);  // a full disk can show up only now
    *size = s.size;
    return ok;
}
