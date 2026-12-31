#include "base/buf.h"
#include "base/console.h"
#include "base/environment.h"
#include "base/file.h"
#include "base/process.h"
#include "base/text.h"
#include "base/utf8.h"
#include "install.h"
#include "staging.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

// ---- how this copy was installed

InstallKind install_kind(Arena *a) {
    if (env_get(a, "APPIMAGE")) return INSTALL_APPIMAGE;
    const char *exe = exe_path(a);
    if (exe && str_starts(exe, "/nix/store/")) return INSTALL_PACKAGE_MANAGER;
    static const char *const DPKG[] = {"dpkg-query", "-W", "-f=${Status}", "asusdisplay", NULL};
    const char *status = run_command(a, DPKG);
    if (status && strstr(status, "install ok installed")) return INSTALL_DEB;
    static const char *const PACMAN[] = {"pacman", "-Qq", "asusdisplay", NULL};
    if (run_command(a, PACMAN)) return INSTALL_PACKAGE_MANAGER;
    return INSTALL_TARBALL;
}

// ---- running programs

typedef enum { RAN_OK, RAN_FAILED, RAN_MISSING } RunResult;

static RunResult run_failed(Err *err) {
    fail_system(err, NULL, errno);
    return RAN_FAILED;
}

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
    for (;;) {
        ssize_t n = read(fd, chunk, sizeof chunk);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        buf_putn(&text, chunk, (size_t)n);
    }
    return str_trim(a, utf8_clean(a, (const u8 *)buf_str(&text), text.len));
}

// Turns this process, a fresh child, into the program.
static void become(const char *const *argv, int stderr_fd) {
    int null = open("/dev/null", O_RDWR);
    dup2(null, STDIN_FILENO);
    dup2(null, STDOUT_FILENO);
    dup2(stderr_fd, STDERR_FILENO);
    signal(SIGPIPE, SIG_DFL);
    execvp(argv[0], (char *const *)argv);
    _exit(127);
}

// Reports what the program wrote to stderr when it fails.
static RunResult run_quietly(Arena *a, const char *const *argv, Err *err) {
    int fd[2];
    if (pipe2(fd, O_CLOEXEC)) return run_failed(err);
    pid_t pid = fork();
    if (pid == 0) become(argv, fd[1]);
    int fork_error = errno;
    close(fd[1]);
    if (pid < 0) {
        close(fd[0]);
        errno = fork_error;
        return run_failed(err);
    }
    char *problem = read_all(a, fd[0]);
    close(fd[0]);
    return wait_for(pid, argv[0], problem, err);
}

// In the user's own terminal, where the program can ask for a password.
static RunResult run_in_terminal(const char *const *argv, Err *err) {
    out_flush();
    pid_t pid = fork();
    if (pid == 0) {
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    if (pid < 0) return run_failed(err);
    return wait_for(pid, argv[0], "", err);
}

static RunResult run(Arena *a, const char *const *argv, bool in_terminal, Err *err) {
    if (!program_exists(argv[0])) {
        fail_system(err, str_fmt(a, "failed to run %s", argv[0]), ENOENT);
        return RAN_MISSING;
    }
    return in_terminal ? run_in_terminal(argv, err) : run_quietly(a, argv, err);
}

// ---- running as root

typedef enum { SUDO_ASKING, SUDO_SILENT, PKEXEC } Elevation;

static RunResult run_elevated(Arena *a, Elevation how, const char *const *command, Err *err) {
    StrList argv = {.arena = a};
    list_push(&argv, how == PKEXEC ? "pkexec" : "sudo");
    if (how == SUDO_SILENT) list_push(&argv, "-n");
    for (; *command; command++)
        list_push(&argv, *command);
    list_push(&argv, NULL);
    return run(a, argv.at, how == SUDO_ASKING, err);
}

// sudo asks in a terminal, pkexec in a window. The other one is tried only when the first is not
// installed, not when the user says no.
static bool run_as_root(Arena *a, const char *const *command, bool interactive, Err *err) {
    if (geteuid() == 0) return run(a, command, interactive, err) == RAN_OK;
    RunResult result = run_elevated(a, interactive ? SUDO_ASKING : PKEXEC, command, err);
    if (result == RAN_MISSING)
        result = run_elevated(a, interactive ? PKEXEC : SUDO_SILENT, command, err);
    return result == RAN_OK;
}

// Starts the new version once this process has ended, or after ten seconds.
static void relaunch(Arena *a, const char *exe) {
    // The variables would tell the new program that it is still the old AppImage.
    static const char SCRIPT[] = "unset APPDIR APPIMAGE ARGV0; pid=\"$1\"; shift; i=0; "
                                 "while kill -0 \"$pid\" 2>/dev/null && [ \"$i\" -lt 50 ]; do "
                                 "sleep 0.2; i=$((i + 1)); done; exec \"$@\"";
    const char *pid = str_fmt(a, "%d", (int)getpid());
    const char *const command[] = {"sh", "-c", SCRIPT, "_", pid, exe, NULL};
    proc_spawn(command, NULL);
}

// Ends an update that went well.
static bool finish(Arena *a, const Download *d, const char *gui, const char *message,
                   UpdateOutcome *out) {
    stage_remove(d->stage);
    if (d->relaunch_gui) relaunch(a, gui);
    *out = (UpdateOutcome){.restarting = true, .message = message};
    return true;
}
// Leaves the staging folder, since the message names a file in it.
static bool leave_to_user(const Download *d, const char *message, UpdateOutcome *out) {
    *out = (UpdateOutcome){.message = message, .url = d->update->release_url};
    return true;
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
static bool replace_program(Arena *a, const char *file, const char *target, Err *err) {
    const char *name = path_name(target);
    if (!*name) return fail(err, "invalid APPIMAGE path");
    int folder_len = (int)(name - target);
    char *temp = str_fmt(a, "%.*s.%s.update.tmp", folder_len, target, name);
    remove_file(temp);
    if (!copy_file(file, temp, err)) {
        remove_file(temp);
        return fail_context(err, "failed to stage AppImage to %s", temp);
    }
    if (chmod(temp, 0755) || rename(temp, target)) {
        fail_system(err, NULL, errno);
        remove_file(temp);
        return fail_context(err, "failed to replace %s", target);
    }
    return true;
}

static bool install_appimage(Arena *a, const Download *d, UpdateOutcome *out, Err *err) {
    const char *target = env_get(a, "APPIMAGE");
    if (!target) return fail(err, "APPIMAGE environment variable is not set");
    if (!replace_program(a, d->file, target, err)) return false;
    const char *done = str_fmt(a, "Updated AppImage to AsusDisplay %s.", d->update->tag);
    return finish(a, d, target, done, out);
}

// ---- Debian package

static char *real_path(Arena *a, const char *path) {
    char *full = realpath(path, NULL);
    char *copy = full ? str_dup(a, full) : NULL;
    free(full);
    return copy;
}

static bool install_deb(Arena *a, const Download *d, UpdateOutcome *out) {
    const char *deb = real_path(a, d->file);
    if (!deb) deb = d->file;
    const char *const command[] = {"apt-get", "install", "-y", deb, NULL};
    Err problem;
    if (!run_as_root(a, command, d->interactive, &problem))
        return leave_to_user(d,
                             str_fmt(a,
                                     "Automatic .deb installation failed (%s). Run manually:\n"
                                     "  sudo apt install %s",
                                     problem.msg, deb),
                             out);
    const char *done = str_fmt(a, "Installed AsusDisplay %s (.deb).", d->update->tag);
    return finish(a, d, "/usr/bin/asusdisplay-gui", done, out);
}

// ---- tarball

static bool unpack(Arena *a, const char *archive, const char *folder, Err *err) {
    if (mkdir(folder, 0700)) return fail_system(err, str_fmt(a, "cannot create %s", folder), errno);
    const char *const command[] = {"tar", "-xzf", archive, "-C", folder, NULL};
    switch (run(a, command, false, err)) {
    case RAN_OK: return true;
    case RAN_MISSING: return false;
    case RAN_FAILED: break;
    }
    return fail_context(err, "tar failed to extract %s", archive);
}

// The script will run as root, so it must be a real file inside the folder we unpacked and not a
// link to somewhere else.
static char *trusted_script(Arena *a, const char *root, const char *folder) {
    char *path = path_join(a, folder, "install.sh");
    struct stat st;
    if (lstat(path, &st) || !S_ISREG(st.st_mode)) return NULL;
    char *real = real_path(a, path);
    bool is_inside = real && str_starts(real, root) && real[strlen(root)] == '/';
    return is_inside ? real : NULL;
}

// At the top of the archive, or in a folder there.
static char *find_install_script(Arena *a, const char *unpacked) {
    const char *root = real_path(a, unpacked);
    if (!root) return NULL;
    char *script = trusted_script(a, root, unpacked);
    StrList names = list_dir(a, unpacked);
    for (size_t i = 0; i < names.len && !script; i++) {
        char *folder = path_join(a, unpacked, names.at[i]);
        struct stat st;
        if (lstat(folder, &st) == 0 && S_ISDIR(st.st_mode))
            script = trusted_script(a, root, folder);
    }
    return script;
}

static bool install_tarball(Arena *a, const Download *d, UpdateOutcome *out, Err *err) {
    char *unpacked = path_join(a, d->stage, "extracted");
    if (!unpack(a, d->file, unpacked, err)) return false;
    char *script = find_install_script(a, unpacked);
    if (!script) return fail(err, "extracted tarball does not contain a regular install.sh");
    chmod(script, 0755);
    const char *const command[] = {"sh", script, NULL};
    Err problem;
    if (!run_as_root(a, command, d->interactive, &problem))
        return leave_to_user(d,
                             str_fmt(a,
                                     "Automatic tarball installation failed (%s). Run manually:\n"
                                     "  sudo sh %s",
                                     problem.msg, script),
                             out);
    const char *gui = "/usr/local/bin/asusdisplay-gui";
    if (!path_is_file(gui)) gui = "asusdisplay-gui";
    const char *done = str_fmt(a, "Installed AsusDisplay %s from tarball.", d->update->tag);
    return finish(a, d, gui, done, out);
}

// ----

bool install_download(Arena *a, const Download *d, UpdateOutcome *out, Err *err) {
    const UpdateInfo *u = d->update;
    switch (u->kind) {
    case INSTALL_APPIMAGE: return install_appimage(a, d, out, err);
    case INSTALL_DEB: return install_deb(a, d, out);
    case INSTALL_TARBALL: return install_tarball(a, d, out, err);
    case INSTALL_WINDOWS_SETUP:
    case INSTALL_WINDOWS_PORTABLE:
    case INSTALL_PACKAGE_MANAGER: break;
    }
    const char *message = str_fmt(
        a, "Cannot automatically apply %s update on Linux. Download %s from %s.",
        install_label(u->kind), u->tag, u->release_url);
    return leave_to_user(d, message, out);
}
