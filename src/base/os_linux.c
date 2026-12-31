// Linux half of base.h: time, files, child processes, output and threads.
#include "base.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

// ---------------------------------------------------------------- time

u64 now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (u64)t.tv_sec * 1000000 + (u64)t.tv_nsec / 1000;
}
u64 now_ms(void) { return now_us() / 1000; }
i64 unix_time(void) { return time(NULL); }
void sleep_ms(u32 ms) {
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
    while (nanosleep(&t, &t) && errno == EINTR) {}
}
LocalTime local_time(void) {
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    return (LocalTime){t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, t.tm_wday};
}

// ---------------------------------------------------------------- files

static bool errno_fail(Err *err) { return fail(err, "%s (os error %d)", strerror(errno), errno); }

bool read_bytes(Arena *a, const char *path, Bytes *out, Err *err) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return errno_fail(err);
    struct stat st;
    size_t cap = fstat(fd, &st) == 0 && st.st_size > 0 ? (size_t)st.st_size : 4096, len = 0;  // procfs and sysfs report size 0 or 4096
    u8 *buf = arena_alloc(a, cap + 1);
    for (ssize_t n;;) {
        if (len == cap) {
            u8 *bigger = arena_alloc(a, cap * 2 + 1);
            memcpy(bigger, buf, len);
            buf = bigger;
            cap *= 2;
        }
        n = read(fd, buf + len, cap - len);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { errno_fail(err); close(fd); return false; }
        if (n == 0) break;
        len += (size_t)n;
    }
    close(fd);
    buf[len] = 0;
    *out = (Bytes){buf, len};
    return true;
}
char *read_text(Arena *a, const char *path) {
    Bytes b;
    return read_bytes(a, path, &b, NULL) ? (char *)b.ptr : NULL;
}

static bool write_fd(int fd, const u8 *p, size_t len) {
    while (len) {
        ssize_t n = write(fd, p, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        p += n;
        len -= (size_t)n;
    }
    return true;
}
static bool write_file(const char *path, const void *data, size_t len, int flags, mode_t mode, Err *err) {
    int fd = open(path, O_WRONLY | O_CREAT | O_CLOEXEC | flags, mode);
    if (fd < 0) return errno_fail(err);
    bool ok = write_fd(fd, data, len);
    if (!ok) errno_fail(err);
    return (close(fd) == 0 || errno_fail(err)) && ok;
}
bool write_bytes(const char *path, const void *data, size_t len, Err *err) { return write_file(path, data, len, O_TRUNC, 0644, err); }
bool write_text(const char *path, const char *text, Err *err) { return write_bytes(path, text, strlen(text), err); }
static bool replace_file(const char *path, const void *data, size_t len, mode_t mode, Err *err) {
    char temp[4096];
    if (snprintf(temp, sizeof temp, "%s.%d.tmp", path, (int)getpid()) >= (int)sizeof temp) return fail(err, "path too long");
    unlink(temp);
    if (!write_file(temp, data, len, O_EXCL, mode, err)) { unlink(temp); return false; }
    if (rename(temp, path)) { errno_fail(err); unlink(temp); return false; }
    return true;
}
bool write_atomic(const char *path, const void *data, size_t len, bool private_file, Err *err) {
    return replace_file(path, data, len, private_file ? 0600 : 0644, err);
}
static bool folder_is_writable(char *path) {
    char *name = strrchr(path, '/') + 1, first = *name;
    *name = 0;
    bool ok = access(path, W_OK) == 0;
    *name = first;
    return ok;
}
bool save_text(const char *path, const char *text, Err *err) {
    char real[PATH_MAX];  // a link stays a link, and the file behind it is replaced
    struct stat st;
    // A new file has nothing to lose. These are written in place: a device, somebody else's file, one with several names, and
    // one whose name leaves no room for that of the temporary file.
    if (!realpath(path, real) || stat(real, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || st.st_nlink > 1
        || access(real, W_OK) || !folder_is_writable(real) || strlen(path_name(real)) > NAME_MAX - 16) return write_text(path, text, err);
    return replace_file(real, text, strlen(text), st.st_mode & 0777, err);
}
bool path_exists(const char *path) { return access(path, F_OK) == 0; }
bool path_is_dir(const char *path) { struct stat st; return stat(path, &st) == 0 && S_ISDIR(st.st_mode); }
bool path_is_file(const char *path) { struct stat st; return stat(path, &st) == 0 && S_ISREG(st.st_mode); }
// The first folder on the way that cannot be created has the real reason.
static bool make_dir(const char *path, bool last, Err *err) {
    if (mkdir(path, 0755) == 0 || (last ? path_is_dir(path) : path_exists(path))) return true;
    return errno_fail(err);
}
bool make_dirs(const char *path, Err *err) {
    char p[4096];
    size_t n = strlen(path);
    if (n >= sizeof p) return fail(err, "%s: %s (os error %d)", path, strerror(ENAMETOOLONG), ENAMETOOLONG);
    memcpy(p, path, n + 1);
    bool ok = true;
    for (char *c = p + 1; ok && n && *c; c++) if (*c == '/') { *c = 0; ok = make_dir(p, false, err); *c = '/'; }
    return (ok && make_dir(p, true, err)) || fail_context(err, "%s", path);
}
bool remove_file(const char *path) { return unlink(path) == 0; }
bool rename_file(const char *from, const char *to) { return rename(from, to) == 0; }
char *path_join(Arena *a, const char *dir, const char *name) { return str_fmt(a, "%s%s%s", dir, str_ends(dir, "/") ? "" : "/", name); }
const char *path_name(const char *path) { const char *s = strrchr(path, '/'); return s ? s + 1 : path; }

static int by_text(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
StrList list_dir(Arena *a, const char *path) {
    StrList l = {.arena = a};
    DIR *d = opendir(path);
    if (!d) return l;
    for (struct dirent *e; (e = readdir(d));) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) list_push(&l, str_dup(a, e->d_name));
    closedir(d);
    if (l.len) qsort(l.at, l.len, sizeof *l.at, by_text);
    return l;
}
const char *env_get(Arena *a, const char *name) { const char *v = getenv(name); return str_empty(v) ? NULL : str_dup(a, v); }
const char *const *program_arguments(Arena *a UNUSED, int *count UNUSED, char **argv) { return (const char *const *)argv; }
char *exe_path(Arena *a) {
    char p[4096];
    ssize_t n = readlink("/proc/self/exe", p, sizeof p);
    return n > 0 && (size_t)n < sizeof p ? str_dupn(a, p, (size_t)n) : NULL;
}
char *temp_dir(Arena *a) { const char *t = env_get(a, "TMPDIR"); return str_dup(a, t ? t : "/tmp"); }
bool random_bytes(void *out, size_t n) {
    for (u8 *p = out; n;) {
        ssize_t got = getrandom(p, MIN(n, (size_t)256), 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return false;
        p += got;
        n -= (size_t)got;
    }
    return true;
}

// ---------------------------------------------------------------- child processes

bool program_exists(const char *name) {
    if (strchr(name, '/')) return access(name, X_OK) == 0;
    const char *path = getenv("PATH");
    for (const char *p = path ? path : "/usr/local/bin:/usr/bin:/bin"; *p;) {
        size_t n = strcspn(p, ":");
        char full[4096];
        if (n && snprintf(full, sizeof full, "%.*s/%s", (int)n, p, name) < (int)sizeof full && access(full, X_OK) == 0) return true;
        p += n + (p[n] == ':');
    }
    return false;
}

static void child_exec(const char *const *argv, int out_fd) {
    int null = open("/dev/null", O_RDWR);
    dup2(null, 0);
    dup2(out_fd >= 0 ? out_fd : null, 1);
    dup2(null, 2);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    signal(SIGPIPE, SIG_DFL);
    execvp(argv[0], (char *const *)argv);
    _exit(127);
}

ProcResult proc_run(Arena *a, const char *const *argv, u32 timeout_ms) {
    ProcResult r = {-1, ""};
    int pipe_fd[2];
    if (!program_exists(argv[0]) || pipe2(pipe_fd, O_CLOEXEC)) return r;
    pid_t pid = fork();
    if (pid == 0) child_exec(argv, pipe_fd[1]);
    close(pipe_fd[1]);
    if (pid < 0) { close(pipe_fd[0]); return r; }
    Buf out = {.arena = a};
    u64 deadline = now_ms() + timeout_ms;
    bool timed_out = false;
    for (char chunk[4096];;) {
        u64 now = now_ms();
        struct pollfd p = {pipe_fd[0], POLLIN, 0};
        if (timeout_ms && now >= deadline) { timed_out = true; break; }
        int ready = poll(&p, 1, timeout_ms ? (int)(deadline - now) : -1);
        if (ready < 0 && errno != EINTR) break;
        if (ready <= 0) continue;
        ssize_t n = read(pipe_fd[0], chunk, sizeof chunk);
        if (n <= 0) break;
        buf_putn(&out, chunk, (size_t)n);
    }
    close(pipe_fd[0]);
    int status = 0;
    if (timed_out) kill(pid, SIGKILL);
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    r.code = !timed_out && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    r.out = buf_str(&out);
    return r;
}

bool proc_spawn(const char *const *argv, Err *err) {
    if (!program_exists(argv[0])) return fail(err, "%s: No such file or directory (os error 2)", argv[0]);
    pid_t pid = fork();
    if (pid == 0) {  // fork twice so that init collects the grandchild
        setsid();
        if (fork() == 0) child_exec(argv, -1);
        _exit(0);
    }
    if (pid < 0) return errno_fail(err);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
    return true;
}

// ---------------------------------------------------------------- output

static struct { char data[1 << 16]; size_t len; bool closed; } g_out;

bool out_flush(void) {
    if (g_out.len && !g_out.closed && !write_fd(1, (const u8 *)g_out.data, g_out.len)) g_out.closed = true;
    g_out.len = 0;
    return !g_out.closed;
}
void out_puts(const char *s) {
    for (size_t n = strlen(s); n;) {
        size_t part = MIN(n, sizeof g_out.data - g_out.len);
        memcpy(g_out.data + g_out.len, s, part);
        g_out.len += part;
        s += part;
        n -= part;
        if (g_out.len == sizeof g_out.data) out_flush();
    }
}
void out_fmt(const char *fmt, ...) {
    char line[4096];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    if (n < (int)sizeof line) { out_puts(line); return; }
    char *big = malloc((size_t)n + 1);
    if (!big) return;
    va_start(args, fmt);
    vsnprintf(big, (size_t)n + 1, fmt, args);
    va_end(args);
    out_puts(big);
    free(big);
}
void err_fmt(const char *fmt, ...) {
    char line[4096];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    out_flush();
    if (n > 0) write_fd(2, (const u8 *)line, MIN((size_t)n, sizeof line - 1));
}

// ---------------------------------------------------------------- threads

void mutex_init(Mutex *m) { pthread_mutex_init(m, NULL); }
void mutex_lock(Mutex *m) { pthread_mutex_lock(m); }
void mutex_unlock(Mutex *m) { pthread_mutex_unlock(m); }
void cond_init(Cond *c) { pthread_cond_init(c, NULL); }
void cond_signal(Cond *c) { pthread_cond_signal(c); }
void cond_wait(Cond *c, Mutex *m, u32 timeout_ms) {
    if (!timeout_ms) { pthread_cond_wait(c, m); return; }
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);  // setting the computer's clock must not change how long this waits
    u64 ns = (u64)t.tv_nsec + (u64)(timeout_ms % 1000) * 1000000;
    t.tv_sec += timeout_ms / 1000 + (time_t)(ns / 1000000000);
    t.tv_nsec = (long)(ns % 1000000000);
    pthread_cond_clockwait(c, m, CLOCK_MONOTONIC, &t);
}

typedef struct { void (*fn)(void *); void *arg; } ThreadStart;
static void *thread_entry(void *p) {
    ThreadStart s = *(ThreadStart *)p;
    free(p);
    s.fn(s.arg);
    return NULL;
}
bool thread_start(Thread *t, void (*fn)(void *), void *arg) {
    ThreadStart *s = malloc(sizeof *s);
    if (!s) return false;
    *s = (ThreadStart){fn, arg};
    if (pthread_create(t, NULL, thread_entry, s) == 0) return true;
    free(s);
    return false;
}
void thread_join(Thread t) { pthread_join(t, NULL); }
void thread_detach(Thread t) { pthread_detach(t); }
