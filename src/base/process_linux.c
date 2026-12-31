#include "process.h"
#include "buf.h"
#include "clock.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

bool program_exists(const char *name) {
    if (strchr(name, '/')) return access(name, X_OK) == 0;
    const char *folder = getenv("PATH");
    if (!folder) folder = "/usr/local/bin:/usr/bin:/bin";
    while (*folder) {
        size_t len = strcspn(folder, ":");
        char path[PATH_MAX];
        int n = snprintf(path, sizeof path, "%.*s/%s", (int)len, folder, name);
        if (len && n < (int)sizeof path && access(path, X_OK) == 0) return true;
        folder += len;
        if (*folder == ':') folder++;
    }
    return false;
}

// ---- in the child, between fork() and exec()

// Puts the program in place of this process, with nothing to read and its errors thrown away.
static _Noreturn void become(const char *const *argv, int output) {
    int nothing = open("/dev/null", O_RDWR);
    dup2(nothing, STDIN_FILENO);
    dup2(output >= 0 ? output : nothing, STDOUT_FILENO);
    dup2(nothing, STDERR_FILENO);
    // What we block and ignore ourselves would otherwise pass on to the program.
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    signal(SIGPIPE, SIG_DFL);
    execvp(argv[0], (char *const *)argv);
    _exit(127);
}

// The program gets a process group, so that it can be killed together with the programs it starts.
// The terminal's Ctrl+C does not reach that group, so the system is asked to end it with us.
static void lead_own_group(pid_t parent) {
    setpgid(0, 0);
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    // The parent may have ended just before that line.
    if (getppid() != parent) _exit(127);
}

// ---- running a program to its end. A deadline is a now_ms(), or 0 for none

// Returns the process and the end of the pipe that its output comes out of, or -1.
static pid_t start_with_pipe(const char *const *argv, int *output) {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC)) return -1;
    pid_t parent = getpid(), child = fork();
    if (child == 0) {
        lead_own_group(parent);
        become(argv, ends[1]);
    }
    close(ends[1]);
    if (child < 0) {
        close(ends[0]);
        return -1;
    }
    // Both sides do this, because either may come first.
    setpgid(child, child);
    *output = ends[0];
    return child;
}

static void read_until(int fd, u64 deadline, Buf *out) {
    char chunk[4096];
    for (;;) {
        u64 now = now_ms();
        if (deadline && now >= deadline) return;
        struct pollfd p = {.fd = fd, .events = POLLIN};
        int ready = poll(&p, 1, deadline ? (int)(deadline - now) : -1);
        if (ready < 0 && errno != EINTR) return;
        if (ready <= 0) continue;
        ssize_t n = read(fd, chunk, sizeof chunk);
        if (n <= 0) return;
        buf_putn(out, chunk, (size_t)n);
    }
}

static bool ends_before(pid_t child, u64 deadline, int *status) {
    while (now_ms() < deadline) {
        if (waitpid(child, status, WNOHANG)) return true;
        sleep_ms(1);
    }
    return false;
}

// Waits for the program to end and returns its code. At the deadline it is killed with all it has
// started, and the result is -1.
static int wait_or_kill(pid_t child, u64 deadline) {
    // Stays 0 if whoever started us had us ignore the end of children: then the system does not
    // tell their code.
    int status = 0;
    if (deadline && ends_before(child, deadline, &status))
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    if (deadline) kill(-child, SIGKILL);
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
    }
    return !deadline && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

ProcResult proc_run(Arena *a, const char *const *argv, u32 timeout_ms) {
    ProcResult failed = {-1, ""};
    if (!program_exists(argv[0])) return failed;
    int output;
    pid_t child = start_with_pipe(argv, &output);
    if (child < 0) return failed;
    u64 deadline = timeout_ms ? now_ms() + timeout_ms : 0;
    Buf out = {.arena = a};
    read_until(output, deadline, &out);
    close(output);
    return (ProcResult){wait_or_kill(child, deadline), buf_str(&out)};
}

// ---- starting a program that goes on by itself

bool proc_spawn(const char *const *argv, Err *err) {
    if (!program_exists(argv[0])) return fail_system(err, argv[0], ENOENT);
    pid_t child = fork();
    if (child < 0) return fail_system(err, NULL, errno);
    if (child == 0) {
        // The child starts the program and ends at once. That leaves the program to init, which
        // then waits for its end in our place.
        setsid();
        if (fork() == 0) become(argv, -1);
        _exit(0);
    }
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {
    }
    return true;
}
