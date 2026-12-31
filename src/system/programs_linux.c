// Running programs from /proc and the window manager, installed ones from .desktop files.
#include "base/environment.h"
#include "base/file.h"
#include "base/json.h"
#include "base/number.h"
#include "base/process.h"
#include "base/text.h"
#include "base/utf8.h"
#include "desktop_entry.h"
#include "program_list.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// ---- running programs

static bool is_utf8(const char *s) {
    return utf8_valid(&(Bytes){(u8 *)s, strlen(s)});
}

// Longer than any program name or rewritten title seen in practice.
typedef struct {
    char text[32 * 1024];
} ProcText;

static bool finish_text(ProcText *out, ssize_t len) {
    if (len <= 0) return false;
    out->text[len] = 0;
    return is_utf8(out->text);
}
// These return false if the process is gone, is not ours to look at, or the text is not UTF-8.
static bool read_proc_file(const char *pid, const char *file, ProcText *out) {
    char path[64];
    snprintf(path, sizeof path, "/proc/%s/%s", pid, file);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t len = read(fd, out->text, sizeof out->text - 1);
    close(fd);
    return finish_text(out, len);
}
static bool read_proc_link(const char *pid, const char *link, ProcText *out) {
    char path[64];
    snprintf(path, sizeof path, "/proc/%s/%s", pid, link);
    return finish_text(out, readlink(path, out->text, sizeof out->text - 1));
}

static void add_program(NameSet *set, const char *command) {
    const char *name = exe_basename(set->names.arena, command);
    if (name) name_set_add(set, name);
}

// A process is listed under its short name, its executable and the name it was started with, since
// they often differ (scripts, wrappers, Wine).
static void add_process(NameSet *set, const char *pid) {
    Arena *a = set->names.arena;
    ProcText text;
    if (read_proc_file(pid, "comm", &text)) name_set_add(set, str_lower(a, str_trim(a, text.text)));
    if (read_proc_link(pid, "exe", &text)) add_program(set, path_name(text.text));
    // Up to the first NUL: argv[0].
    if (read_proc_file(pid, "cmdline", &text)) add_program(set, text.text);
}
static StrList running_processes(Arena *a) {
    NameSet set = {.names = {.arena = a}};
    DIR *proc = opendir("/proc");
    if (!proc) return set.names;
    for (struct dirent *e; (e = readdir(proc));)
        if (is_digit((u8)*e->d_name)) add_process(&set, e->d_name);
    closedir(proc);
    return set.names;
}

// ---- the window in front

static const char *hyprland_window_class(Arena *a) {
    const char *const COMMAND[] = {"hyprctl", "activewindow", "-j", NULL};
    const char *reply = run_command(a, COMMAND);
    if (!reply) return NULL;
    const char *class = json_str(json_get(json_parse(a, reply, NULL), "class"), "");
    return *class ? str_lower(a, class) : NULL;
}
static const char *x11_window_program(Arena *a) {
    const char *const COMMAND[] = {"xdotool", "getwindowfocus", "getwindowpid", NULL};
    const char *reply = run_command(a, COMMAND);
    i64 pid;
    if (!reply || !parse_number(reply, &pid) || pid < 0) return NULL;
    const char *comm = read_text(a, str_fmt(a, "/proc/%lld/comm", (long long)pid));
    return is_blank(comm) ? NULL : str_lower(a, str_trim(a, comm));
}

RunningApps running_apps(Arena *a) {
    const char *foreground = hyprland_window_class(a);
    if (!foreground) foreground = x11_window_program(a);
    return (RunningApps){.foreground = foreground, .processes = running_processes(a)};
}

// ---- .desktop files

static void find_desktop_files(AppList *l, const char *dir) {
    Arena *a = l->seen.names.arena;
    StrList files = list_dir(a, dir);
    for (size_t i = 0; i < files.len; i++) {
        InstalledApp app;
        if (!str_ends(files.at[i], ".desktop")) continue;
        const char *text = read_text(a, path_join(a, dir, files.at[i]));
        if (text && is_utf8(text) && desktop_entry_parse(a, text, &app))
            app_list_add(l, app.name, app.process);
    }
}

void find_menu_entries(AppList *l) {
    Arena *a = l->seen.names.arena;
    const char *home = env_get(a, "HOME");
    find_desktop_files(l, "/usr/share/applications");
    if (home) find_desktop_files(l, path_join(a, home, ".local/share/applications"));
}
