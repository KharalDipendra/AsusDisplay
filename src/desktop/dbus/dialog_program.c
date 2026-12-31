// The file dialog of a program, for desktops without a portal: zenity and kdialog show one and
// print the path that was chosen. A thread waits for that.
#include "session.h"
#include "base/process.h"
#include "base/str_list.h"
#include "base/text.h"
#include "base/thread.h"
#include <stdlib.h>
#include <string.h>

static const char *const *zenity_command(Arena *a, const DialogOptions *o, const char *pattern,
                                         const char *start) {
    StrList words = {.arena = a};
    list_push(&words, "zenity");
    list_push(&words, "--file-selection");
    list_push(&words, str_fmt(a, "--title=%s", o->title));
    list_push(&words, str_fmt(a, "--file-filter=%s", pattern));
    list_push(&words, str_fmt(a, "--filename=%s", start));
    if (o->kind == DIALOG_OPEN_FOLDER) list_push(&words, "--directory");
    if (o->kind == DIALOG_SAVE_FILE) {
        list_push(&words, "--save");
        list_push(&words, "--confirm-overwrite");
    }
    list_push(&words, NULL);
    return words.at;
}

static const char *const *kdialog_command(Arena *a, const DialogOptions *o, const char *pattern,
                                          const char *start) {
    static const char *const KINDS[] = {
        [DIALOG_OPEN_FILE] = "--getopenfilename",
        [DIALOG_SAVE_FILE] = "--getsavefilename",
        [DIALOG_OPEN_FOLDER] = "--getexistingdirectory",
    };
    StrList words = {.arena = a};
    list_push(&words, "kdialog");
    list_push(&words, "--title");
    list_push(&words, o->title);
    list_push(&words, KINDS[o->kind]);
    list_push(&words, start);
    if (o->kind != DIALOG_OPEN_FOLDER) list_push(&words, pattern);
    list_push(&words, NULL);
    return words.at;
}

// Whichever there is, and KDE's own on KDE. NULL when there is none.
static const char *const *dialog_command(Arena *a, const DialogOptions *o) {
    const char *session = getenv("XDG_CURRENT_DESKTOP"), *home = getenv("HOME");
    const char *folder = str_empty(home) ? "." : home;
    const char *pattern = o->filter ? str_fmt(a, "*.%s", o->filter) : "*";
    const char *start = str_fmt(a, "%s/%s", folder, o->name ? o->name : "");
    bool on_kde = session && strstr(session, "KDE");
    bool zenity = program_exists("zenity");
    if (program_exists("kdialog") && (on_kde || !zenity))
        return kdialog_command(a, o, pattern, start);
    return zenity ? zenity_command(a, o, pattern, start) : NULL;
}

// On its own thread.
static void wait_for_program(void *command) {
    enum { NO_LIMIT = 0 };
    FileDialog *d = &buses.dialog;
    d->printed = proc_run(&d->arena, command, NO_LIMIT);
    atomic_store(&d->program_ended, true);
    desktop_wake();
}

bool dialog_program_start(void) {
    FileDialog *d = &buses.dialog;
    const char *const *command = dialog_command(&d->arena, &d->wanted);
    if (!command) return false;
    atomic_store(&d->program_ended, false);
    d->state = PROGRAM_SHOWS_IT;
    return thread_start(&d->program, wait_for_program, (void *)command);
}

void file_dialog_woken(void) {
    FileDialog *d = &buses.dialog;
    if (d->state != PROGRAM_SHOWS_IT || !atomic_load(&d->program_ended)) return;
    thread_join(d->program);
    char *path = d->printed.code == 0 ? d->printed.out : NULL;
    // The first line.
    if (path) path[strcspn(path, "\r\n")] = 0;
    file_dialog_closed(str_empty(path) ? NULL : path);
}
