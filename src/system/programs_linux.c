// Linux half of appsync.h: /proc, the window manager and .desktop files.
#include "base/environment.h"
#include "base/file.h"
#include "base/json.h"
#include "base/number.h"
#include "base/process.h"
#include "base/text.h"
#include "base/utf8.h"
#include "programs.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// ---- running programs

static bool is_utf8(const char *s) {
    return utf8_valid(&(Bytes){(u8 *)s, strlen(s)});
}

typedef struct {
    char text[32 * 1024];
} ProcText; // longer than any program name or rewritten title seen in practice

// Reads /proc/<pid>/<file> as text. False if the process is gone, is not ours to look at, or the
// text is not UTF-8.
static bool read_proc(const char *pid, const char *file, bool is_link, ProcText *out) {
    char path[64];
    snprintf(path, sizeof path, "/proc/%s/%s", pid, file);
    ssize_t n = -1;
    if (is_link) {
        n = readlink(path, out->text, sizeof out->text - 1);
    } else {
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) return false;
        n = read(fd, out->text, sizeof out->text - 1);
        close(fd);
    }
    if (n <= 0) return false;
    out->text[n] = 0;
    return is_utf8(out->text);
}

static void add_program(NameSet *set, const char *command) {
    const char *name = exe_basename(set->names.arena, command);
    if (name) name_set_add(set, name);
}

// A process is listed under its short name, its executable and the name it was started with, since
// they often differ (scripts, wrappers, Wine).
static StrList running_processes(Arena *a) {
    NameSet set = {.names = {.arena = a}};
    DIR *proc = opendir("/proc");
    if (!proc) return set.names;
    ProcText text;
    for (struct dirent *e; (e = readdir(proc));) {
        const char *pid = e->d_name;
        if (!is_digit((u8)*pid)) continue;
        if (read_proc(pid, "comm", false, &text))
            name_set_add(&set, str_lower(a, str_trim(a, text.text)));
        if (read_proc(pid, "exe", true, &text)) add_program(&set, path_name(text.text));
        if (read_proc(pid, "cmdline", false, &text))
            add_program(&set, text.text); // up to the first NUL: argv[0]
    }
    closedir(proc);
    return set.names;
}

static const char *hyprland_window_class(Arena *a) {
    const char *reply = run_command(a,
                                    (const char *const[]){"hyprctl", "activewindow", "-j", NULL});
    const char *class = reply ? json_str(json_get(json_parse(a, reply, NULL), "class"), "") : "";
    return *class ? str_lower(a, class) : NULL;
}
static const char *x11_window_program(Arena *a) {
    const char *reply = run_command(
        a, (const char *const[]){"xdotool", "getwindowfocus", "getwindowpid", NULL});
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
