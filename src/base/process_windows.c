#include "process.h"
#include "buf.h"
#include "clock.h"
#include "text.h"
#include "thread.h"
#include "utf16.h"
#include <windows.h>
#include <string.h>

bool program_exists(const char *name) {
    Arena t = {0};
    bool found = SearchPathW(NULL, utf16(&t, name), L".exe", 0, NULL, NULL) != 0;
    arena_release(&t);
    return found;
}

// ---- the command line: one string, which each program takes apart by the same rules

static void put_times(Buf *b, char c, size_t count) {
    while (count--)
        buf_putc(b, c);
}

// Inside quotes, backslashes count only in front of a quote: there each has to be doubled.
static void put_quoted(Buf *b, const char *arg) {
    buf_putc(b, '"');
    for (;; arg++) {
        size_t slashes = strspn(arg, "\\");
        arg += slashes;
        bool before_quote = *arg == '"' || !*arg;
        put_times(b, '\\', before_quote ? slashes * 2 : slashes);
        if (!*arg) break;
        if (*arg == '"') buf_putc(b, '\\');
        buf_putc(b, *arg);
    }
    buf_putc(b, '"');
}

static wchar_t *command_line(Arena *a, const char *const *argv) {
    Buf line = {.arena = a};
    for (size_t i = 0; argv[i]; i++) {
        if (i) buf_putc(&line, ' ');
        bool is_plain = *argv[i] && !strpbrk(argv[i], " \t\"");
        if (is_plain)
            buf_puts(&line, argv[i]);
        else
            put_quoted(&line, argv[i]);
    }
    return utf16(a, buf_str(&line));
}

// `output` may be NULL when nobody reads it.
static bool create_process(const char *const *argv, HANDLE output, DWORD flags,
                           PROCESS_INFORMATION *process) {
    Arena t = {0};
    STARTUPINFOW startup = {
        .cb = sizeof startup,
        .dwFlags = output ? STARTF_USESTDHANDLES : 0,
        .hStdOutput = output,
    };
    bool ok = CreateProcessW(NULL, command_line(&t, argv), NULL, NULL, output != NULL,
                             CREATE_NO_WINDOW | flags, NULL, NULL, &startup, process);
    DWORD code = GetLastError();
    arena_release(&t);
    SetLastError(code);
    return ok;
}

// ---- running a program to its end

typedef struct {
    HANDLE process;
    // Holds the program and everything it starts, so that all of it can be ended at once.
    HANDLE job;
    HANDLE output;
} Running;

static bool start_in_job(const char *const *argv, Running *r) {
    SECURITY_ATTRIBUTES inherited = {.nLength = sizeof inherited, .bInheritHandle = TRUE};
    HANDLE write_end;
    if (!CreatePipe(&r->output, &write_end, &inherited, 0)) return false;
    SetHandleInformation(r->output, HANDLE_FLAG_INHERIT, 0);
    PROCESS_INFORMATION p;
    bool started = create_process(argv, write_end, CREATE_SUSPENDED, &p);
    CloseHandle(write_end);
    if (!started) {
        CloseHandle(r->output);
        return false;
    }
    // It has to be in the job before its first step, or what it starts could get away.
    r->process = p.hProcess;
    r->job = CreateJobObjectW(NULL, NULL);
    AssignProcessToJobObject(r->job, r->process);
    ResumeThread(p.hThread);
    CloseHandle(p.hThread);
    return true;
}

// Reading from a pipe cannot be given a time limit, so a thread of its own does it. It has an arena
// of its own too, since the caller's belongs to the caller's thread.
typedef struct {
    HANDLE pipe;
    Arena arena;
    Buf out;
} PipeReader;

static void read_pipe(void *arg) {
    PipeReader *reader = arg;
    char chunk[4096];
    for (DWORD n; ReadFile(reader->pipe, chunk, sizeof chunk, &n, NULL) && n;)
        buf_putn(&reader->out, chunk, n);
}

// A deadline is a now_ms(), or 0 for none. False when time is up.
static bool wait_until(HANDLE h, u64 deadline) {
    DWORD left = INFINITE;
    if (deadline) {
        u64 now = now_ms();
        left = now < deadline ? (DWORD)(deadline - now) : 0;
    }
    return WaitForSingleObject(h, left) == WAIT_OBJECT_0;
}

ProcResult proc_run(Arena *a, const char *const *argv, u32 timeout_ms) {
    ProcResult result = {-1, ""};
    Running r;
    if (!start_in_job(argv, &r)) return result;
    u64 deadline = timeout_ms ? now_ms() + timeout_ms : 0;
    PipeReader reader = {.pipe = r.output};
    reader.out.arena = &reader.arena;
    Thread thread;
    bool reading = thread_start(&thread, read_pipe, &reader);
    bool ended = (!reading || wait_until(thread, deadline)) && wait_until(r.process, deadline);
    // This also closes the other end of the pipe, which lets the reader finish.
    if (!ended) TerminateJobObject(r.job, 1);
    if (reading) thread_join(thread);
    DWORD code;
    if (ended && GetExitCodeProcess(r.process, &code)) result.code = (int)code;
    result.out = str_dup(a, buf_str(&reader.out));
    arena_release(&reader.arena);
    CloseHandle(r.output);
    CloseHandle(r.job);
    CloseHandle(r.process);
    return result;
}

// ---- starting a program that goes on by itself

bool proc_spawn(const char *const *argv, Err *err) {
    PROCESS_INFORMATION p;
    if (!create_process(argv, NULL, 0, &p)) return fail_system(err, NULL, system_error());
    CloseHandle(p.hThread);
    CloseHandle(p.hProcess);
    return true;
}
