#include "base/buf.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/process.h"
#include "base/text.h"
#include "base/utf8.h"
#include "install.h"
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static bool errno_fail(Err *err) {
    return fail_system(err, NULL, errno);
}

// ---- staging folder

bool stage_make(const char *dir, bool *exists, Err *err) {
    if (mkdir(dir, 0700) == 0) return true;
    *exists = errno == EEXIST;
    return errno_fail(err);
}
static bool make_private_folders(char *path, Err *err) {
    for (char *c = path + 1; *c; c++) {
        if (*c != '/') continue;
        *c = 0;
        mkdir(path, 0700);
        *c = '/';
    }
    return mkdir(path, 0700) == 0 || (errno == EEXIST && path_is_dir(path)) || errno_fail(err);
}
char *stage_base(Arena *a, Err *err) {
    const char *runtime = env_get(a, "XDG_RUNTIME_DIR"), *home = env_get(a, "HOME");
    if (!runtime && !home) {
        fail(err, "cannot determine private staging directory (XDG_RUNTIME_DIR/HOME unset)");
        return NULL;
    }
    char *base = runtime ? path_join(a, runtime, "asusdisplay")
                         : path_join(a, home, ".cache/asusdisplay");
    if (!make_private_folders(base, err)) {
        fail_context(err, "cannot create %s", base);
        return NULL;
    }
    chmod(base, 0700);
    return base;
}

static int remove_entry(const char *path, UNUSED const struct stat *st, UNUSED int type,
                        UNUSED struct FTW *at) {
    return remove(path);
}
void stage_remove(const char *dir) {
    nftw(dir, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
} // never follows a link out of the folder

// ---- running programs

typedef enum { RAN_OK, RAN_FAILED, RAN_MISSING } RunResult;

// Waits for a program to end. `problem` is what it wrote to stderr, which says more than its exit
// code; empty when unknown.
static RunResult wait_for(pid_t pid, const char *program, const char *problem, Err *err) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (status == 0) return RAN_OK;
    if (*problem)
        fail(err, "%s", problem);
    else if (WIFSIGNALED(status))
        fail(err, "%s exited with signal: %d", program, WTERMSIG(status));
    else
        fail(err, "%s exited with exit status: %d", program, WEXITSTATUS(status));
    return RAN_FAILED;
}

static char *read_all(Arena *a, int fd) {
    Buf text = {.arena = a};
    char chunk[4096];
    for (ssize_t n; (n = read(fd, chunk, sizeof chunk)) > 0 || (n < 0 && errno == EINTR);)
        if (n > 0) buf_putn(&text, chunk, (size_t)n);
    return str_trim(a, utf8_clean(a, (const u8 *)buf_str(&text), text.len));
}

static void become(const char *const *argv, int stderr_fd) {
    int null = open("/dev/null", O_RDWR);
    dup2(null, 0);
    dup2(null, 1);
    dup2(stderr_fd, 2);
    signal(SIGPIPE, SIG_DFL);
    execvp(argv[0], (char *const *)argv);
    _exit(127);
}
// Runs a program and reports what it wrote to stderr when it fails.
static RunResult run_quietly(Arena *a, const char *const *argv, Err *err) {
    int fd[2];
    if (pipe2(fd, O_CLOEXEC)) {
        errno_fail(err);
        return RAN_FAILED;
    }
    pid_t pid = fork();
    if (pid == 0) become(argv, fd[1]);
    close(fd[1]);
    if (pid < 0) {
        errno_fail(err);
        close(fd[0]);
        return RAN_FAILED;
    }
    char *problem = read_all(a, fd[0]);
    close(fd[0]);
    return wait_for(pid, argv[0], problem, err);
}
// Runs a program in the user's own terminal, where it can ask for a password.
static RunResult run_in_terminal(const char *const *argv, Err *err) {
    out_flush();
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    if (pid < 0) {
        errno_fail(err);
        return RAN_FAILED;
    }
    return wait_for(pid, argv[0], "", err);
}
static RunResult run(Arena *a, const char *const *argv, bool in_terminal, Err *err) {
    if (!program_exists(argv[0])) {
        fail_system(err, str_fmt(a, "failed to run %s", argv[0]), ENOENT);
        return RAN_MISSING;
    }
    return in_terminal ? run_in_terminal(argv, err) : run_quietly(a, argv, err);
}

static RunResult run_elevated(Arena *a, const char *helper, const char *option,
                              const char *const *command, bool in_terminal, Err *err) {
    StrList argv = {.arena = a};
    list_push(&argv, helper);
    if (option) list_push(&argv, option);
    for (; *command; command++)
        list_push(&argv, *command);
    list_push(&argv, NULL);
    return run(a, argv.at, in_terminal, err);
}
// sudo asks in a terminal, pkexec in a window. The other one is tried only when the first is not
// installed, not when the user says no.
static bool run_as_root(Arena *a, const char *const *command, bool interactive, Err *err) {
    if (geteuid() == 0) return run(a, command, interactive, err) == RAN_OK;
    RunResult r;
    if (interactive) {
        r = run_elevated(a, "sudo", NULL, command, true, err);
        if (r == RAN_MISSING) r = run_elevated(a, "pkexec", NULL, command, false, err);
    } else {
        r = run_elevated(a, "pkexec", NULL, command, false, err);
        if (r == RAN_MISSING) r = run_elevated(a, "sudo", "-n", command, false, err);
    }
    return r == RAN_OK;
}

// Starts the new version once this process has ended, or after ten seconds.
static void relaunch(Arena *a, const char *exe) {
    // The variables would tell the new program that it is still the old AppImage.
    static const char script[] =
        "unset APPDIR APPIMAGE ARGV0; pid=\"$1\"; shift; i=0; "
        "while kill -0 \"$pid\" 2>/dev/null && [ \"$i\" -lt 50 ]; do sleep 0.2; i=$((i + 1)); done; exec \"$@\"";
    proc_spawn(
        (const char *[]){"sh", "-c", script, "_", str_fmt(a, "%d", (int)getpid()), exe, NULL},
        NULL);
}

// ---- AppImage

static bool copy_file(const char *from, const char *to, Err *err) {
    Arena t = {0};
    Bytes data;
    bool ok = read_bytes(&t, from, &data, err) && write_bytes(to, data.ptr, data.len, err);
    arena_release(&t);
    return ok;
}

// The new file is prepared next to the old one, so that the last step is a rename and the program
// is never half-written.
static bool apply_appimage(Arena *a, const UpdateInfo *u, const char *stage, const char *asset,
                           bool relaunch_gui, UpdateOutcome *out, Err *err) {
    const char *target = env_get(a, "APPIMAGE");
    if (!target) return fail(err, "APPIMAGE environment variable is not set");
    const char *name = path_name(target);
    if (!*name) return fail(err, "invalid APPIMAGE path");
    char *temp = str_fmt(a, "%.*s.%s.update.tmp", (int)(name - target), target, name);
    remove_file(temp);
    if (!copy_file(asset, temp, err)) {
        remove_file(temp);
        return fail_context(err, "failed to stage AppImage to %s", temp);
    }
    if (chmod(temp, 0755) || rename(temp, target)) {
        errno_fail(err);
        remove_file(temp);
        return fail_context(err, "failed to replace %s", target);
    }
    stage_remove(stage);
    if (relaunch_gui) relaunch(a, target);
    return updated(out, str_fmt(a, "Updated AppImage to AsusDisplay %s.", u->tag));
}

// ---- Debian package

static char *real_path(Arena *a, const char *path) {
    char *full = realpath(path, NULL), *copy = full ? str_dup(a, full) : NULL;
    free(full);
    return copy;
}

static bool apply_deb(Arena *a, const UpdateInfo *u, const char *stage, const char *asset,
                      bool relaunch_gui, bool interactive, UpdateOutcome *out) {
    Err err;
    const char *deb = real_path(a, asset);
    if (!deb) deb = asset;
    if (!run_as_root(a, (const char *[]){"apt-get", "install", "-y", deb, NULL}, interactive, &err))
        return ask_for_manual_update(
            out, u,
            str_fmt(a,
                    "Automatic .deb installation failed (%s). Run manually:\n  sudo apt install %s",
                    err.msg, deb));
    stage_remove(stage);
    if (relaunch_gui) relaunch(a, "/usr/bin/asusdisplay-gui");
    return updated(out, str_fmt(a, "Installed AsusDisplay %s (.deb).", u->tag));
}

// ---- tarball

// The script will run as root, so it must be a real file inside the folder we unpacked and not a
// link to somewhere else.
static char *trusted_script(Arena *a, const char *root, const char *folder) {
    char *path = path_join(a, folder, "install.sh");
    struct stat st;
    if (lstat(path, &st) || !S_ISREG(st.st_mode)) return NULL;
    char *real = real_path(a, path);
    return real && str_starts(real, root) && real[strlen(root)] == '/' ? real : NULL;
}
static char *find_install_script(Arena *a, const char *extracted) {
    const char *root = real_path(a, extracted);
    if (!root) return NULL;
    char *script = trusted_script(a, root, extracted);
    StrList names = list_dir(a, extracted);
    for (size_t i = 0; i < names.len && !script; i++) {
        char *folder = path_join(a, extracted, names.at[i]);
        struct stat st;
        if (lstat(folder, &st) == 0 && S_ISDIR(st.st_mode))
            script = trusted_script(a, root, folder);
    }
    return script;
}

static bool apply_tarball(Arena *a, const UpdateInfo *u, const char *stage, const char *asset,
                          bool relaunch_gui, bool interactive, UpdateOutcome *out, Err *err) {
    char *extracted = path_join(a, stage, "extracted");
    if (mkdir(extracted, 0700))
        return fail_system(err, str_fmt(a, "cannot create %s", extracted), errno);
    RunResult r = run(a, (const char *[]){"tar", "-xzf", asset, "-C", extracted, NULL}, false, err);
    if (r != RAN_OK)
        return r == RAN_FAILED ? fail_context(err, "tar failed to extract %s", asset) : false;
    char *script = find_install_script(a, extracted);
    if (!script) return fail(err, "extracted tarball does not contain a regular install.sh");
    chmod(script, 0755);
    if (!run_as_root(a, (const char *[]){"sh", script, NULL}, interactive, err))
        return ask_for_manual_update(
            out, u,
            str_fmt(a, "Automatic tarball installation failed (%s). Run manually:\n  sudo sh %s",
                    err->msg, script));
    stage_remove(stage);
    if (relaunch_gui)
        relaunch(a, path_is_file("/usr/local/bin/asusdisplay-gui")
                        ? "/usr/local/bin/asusdisplay-gui"
                        : "asusdisplay-gui");
    return updated(out, str_fmt(a, "Installed AsusDisplay %s from tarball.", u->tag));
}

bool apply_download(Arena *a, const UpdateInfo *u, const char *stage, const char *asset,
                    bool relaunch_gui, bool interactive, UpdateOutcome *out, Err *err) {
    Err unused;
    if (!err) err = &unused;
    switch (u->kind) {
    case INSTALL_APPIMAGE: return apply_appimage(a, u, stage, asset, relaunch_gui, out, err);
    case INSTALL_DEB: return apply_deb(a, u, stage, asset, relaunch_gui, interactive, out);
    case INSTALL_TARBALL:
        return apply_tarball(a, u, stage, asset, relaunch_gui, interactive, out, err);
    default:
        return ask_for_manual_update(
            out, u,
            str_fmt(a, "Cannot automatically apply %s update on Linux. Download %s from %s.",
                    install_label(u->kind), u->tag, u->release_url));
    }
}
