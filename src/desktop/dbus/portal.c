// What the desktop does for us over the session bus: notifications, the light or dark preference, file dialogs and opening links.
#include "desktop/desktop_linux.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>

static const char PORTAL[] = "org.freedesktop.portal.Desktop", PORTAL_PATH[] = "/org/freedesktop/portal/desktop";
static const char SETTINGS_INTERFACE[] = "org.freedesktop.portal.Settings";
static const char APPEARANCE[] = "org.freedesktop.appearance", COLOR_SCHEME[] = "color-scheme";

// ---------------------------------------------------------------- light or dark

static u32 scheme_request;
static enum { SCHEME_ANY, SCHEME_DARK, SCHEME_LIGHT } scheme;         // the portal's own numbers

void portal_start(void) {
    DBus *bus = session_bus();
    scheme = SCHEME_ANY;
    dbus_watch(bus, "type='signal',interface='org.freedesktop.portal.Settings',member='SettingChanged',arg0='org.freedesktop.appearance'");
    dbus_watch(bus, "type='signal',interface='org.freedesktop.portal.Request',member='Response'");
    dbus_watch_owner(bus, PORTAL);
    // Not waited for: the first question may have to start the portal, which can take a second.
    dbus_begin_call(bus, PORTAL, PORTAL_PATH, SETTINGS_INTERFACE, "Read", "ss");
    put_text(&bus->out, APPEARANCE);
    put_text(&bus->out, COLOR_SCHEME);
    scheme_request = dbus_send(bus);
}
bool portal_prefers_dark(bool otherwise) { return scheme == SCHEME_ANY ? otherwise : scheme == SCHEME_DARK; }

static void use_scheme(BusReader value) {
    while (reader_is(&value, "v")) value = read_variant(&value);      // Read wraps it twice
    if (!reader_is(&value, "u")) return;
    bool before = desktop_prefers_dark();
    u32 number = read_u32(&value);
    if (!value.ok) return;
    scheme = number == SCHEME_DARK || number == SCHEME_LIGHT ? number : SCHEME_ANY;
    if (desktop_prefers_dark() != before) push_event((Event){.kind = EV_THEME});
}

// ---------------------------------------------------------------- file dialogs

// The portal shows the dialog and sends the answer later as a signal. Without a portal, zenity or kdialog shows it and prints the path.
static struct {
    enum { CLOSED, PORTAL_ASKED, PORTAL_SHOWS_IT, PROGRAM_SHOWS_IT } state;
    Arena arena;                                                      // of all texts here
    DialogOptions wanted;
    char *path;                                                       // what was chosen
    u32 call;                                                         // our question to the portal
    const char *request;                                              // the object that will send the answer
    Thread program;
    atomic_bool program_ended;
    ProcResult printed;
} dialog;

static void dialog_closed(char *path) {
    dialog.state = CLOSED;
    dialog.path = path;
    push_event((Event){.kind = EV_DIALOG});
}
const char *dialog_path(void) { return dialog.path; }

static char *path_from_uri(Arena *a, const char *uri) {
    const char *path = str_starts(uri, "file://") ? strchr(uri + 7, '/') : NULL;  // past a host name
    return path ? percent_decode(a, path) : NULL;
}

static void dialog_answered(const DBusMessage *m) {
    BusReader r = dbus_body(m);
    char *path = NULL;
    u32 result = read_u32(&r);
    BusReader entries = read_array(&r);
    while (read_item(&entries)) {
        read_struct(&entries);
        const char *key = read_text_value(&entries);
        BusReader value = read_variant(&entries);
        if (result || !str_eq(key, "uris") || !reader_is(&value, "as")) continue;
        BusReader uris = read_array(&value);
        if (read_item(&uris)) path = path_from_uri(&dialog.arena, read_text_value(&uris));
    }
    dialog_closed(path);
}

static void put_filter(BusWriter *w, Arena *a, const char *extension) {
    put_struct(w);
    put_text(w, "filters");
    put_signature(w, "a(sa(us))");
    BusArray filters = put_array(w, 8);
    put_struct(w);
    put_text(w, str_fmt(a, "*.%s", extension));
    BusArray patterns = put_array(w, 8);
    put_struct(w);
    put_u32(w, 0);                                                    // 0: a file name pattern
    put_text(w, str_fmt(a, "*.%s", extension));
    put_array_end(w, patterns);
    put_array_end(w, filters);
}

static void put_folder(BusWriter *w, const char *folder) {
    put_struct(w);
    put_text(w, "current_folder");
    put_signature(w, "ay");
    BusArray bytes = put_array(w, 1);
    for (const char *c = folder; *c; c++) put_byte(w, (u8)*c);
    put_byte(w, 0);
    put_array_end(w, bytes);
}

static bool ask_portal(void) {
    static u32 number;
    DBus *bus = session_bus();
    if (!bus) return false;
    Arena *a = &dialog.arena;
    const DialogOptions *o = &dialog.wanted;
    const char *home = getenv("HOME"), *token = str_fmt(a, "asusdisplay%u", ++number), *sender = str_replace(a, bus->name + 1, ".", "_");
    bool save = o->kind == DIALOG_SAVE_FILE;
    dialog.request = str_fmt(a, "%s/request/%s/%s", PORTAL_PATH, sender, token);
    dbus_begin_call(bus, PORTAL, PORTAL_PATH, "org.freedesktop.portal.FileChooser", save ? "SaveFile" : "OpenFile", "ssa{sv}");
    put_text(&bus->out, the_window.id ? str_fmt(a, "x11:%x", the_window.id) : "");
    put_text(&bus->out, o->title);
    BusArray options = put_array(&bus->out, 8);
    put_entry_text(&bus->out, "handle_token", token);
    put_entry_u32(&bus->out, "modal", "b", true);
    if (o->kind == DIALOG_OPEN_FOLDER) put_entry_u32(&bus->out, "directory", "b", true);
    if (o->name) put_entry_text(&bus->out, "current_name", o->name);
    if (save && !str_empty(home)) put_folder(&bus->out, home);
    if (o->filter) put_filter(&bus->out, a, o->filter);
    put_array_end(&bus->out, options);
    dialog.call = dbus_send(bus);
    return dialog.call != 0;
}

static void run_dialog_program(void *argv) {
    dialog.printed = proc_run(&dialog.arena, argv, 0);                // the arena is this thread's until it says that it has ended
    atomic_store(&dialog.program_ended, true);
    desktop_wake();
}

static const char *const *zenity_command(Arena *a, const DialogOptions *o, const char *pattern, const char *start) {
    StrList words = {.arena = a};
    list_push(&words, "zenity");
    list_push(&words, "--file-selection");
    list_push(&words, str_fmt(a, "--title=%s", o->title));
    list_push(&words, str_fmt(a, "--file-filter=%s", pattern));
    list_push(&words, str_fmt(a, "--filename=%s", start));
    if (o->kind == DIALOG_OPEN_FOLDER) list_push(&words, "--directory");
    if (o->kind == DIALOG_SAVE_FILE) list_push(&words, "--save");
    if (o->kind == DIALOG_SAVE_FILE) list_push(&words, "--confirm-overwrite");
    list_push(&words, NULL);
    return words.at;
}
static const char *const *kdialog_command(Arena *a, const DialogOptions *o, const char *pattern, const char *start) {
    static const char *const options[] = {
        [DIALOG_OPEN_FILE] = "--getopenfilename", [DIALOG_SAVE_FILE] = "--getsavefilename", [DIALOG_OPEN_FOLDER] = "--getexistingdirectory",
    };
    StrList words = {.arena = a};
    list_push(&words, "kdialog");
    list_push(&words, "--title");
    list_push(&words, o->title);
    list_push(&words, options[o->kind]);
    list_push(&words, start);
    if (o->kind != DIALOG_OPEN_FOLDER) list_push(&words, pattern);
    list_push(&words, NULL);
    return words.at;
}

static bool start_dialog_program(void) {
    Arena *a = &dialog.arena;
    const DialogOptions *o = &dialog.wanted;
    const char *session = getenv("XDG_CURRENT_DESKTOP"), *home = getenv("HOME");
    const char *pattern = o->filter ? str_fmt(a, "*.%s", o->filter) : "*";
    const char *start = str_fmt(a, "%s/%s", str_empty(home) ? "." : home, o->name ? o->name : "");
    bool zenity = program_exists("zenity"), kde = program_exists("kdialog") && (!zenity || (session && strstr(session, "KDE")));
    if (!kde && !zenity) return false;
    const char *const *argv = kde ? kdialog_command(a, o, pattern, start) : zenity_command(a, o, pattern, start);
    atomic_store(&dialog.program_ended, false);
    dialog.state = PROGRAM_SHOWS_IT;
    return thread_start(&dialog.program, run_dialog_program, (void *)argv);
}

void dialog_program_check(void) {
    if (dialog.state != PROGRAM_SHOWS_IT || !atomic_load(&dialog.program_ended)) return;
    thread_join(dialog.program);
    char *path = dialog.printed.code == 0 ? dialog.printed.out : NULL;
    if (path) path[strcspn(path, "\r\n")] = 0;
    dialog_closed(str_empty(path) ? NULL : path);
}

static void ask_without_portal(void) {
    if (!start_dialog_program()) dialog_closed(NULL);
}

static char *copy_or_null(Arena *a, const char *text) { return text ? str_dup(a, text) : NULL; }

bool dialog_open(const DialogOptions *o) {
    if (dialog.state != CLOSED) return false;
    Arena *a = &dialog.arena;
    arena_reset(a);
    dialog.path = NULL;
    dialog.wanted = (DialogOptions){o->kind, copy_or_null(a, o->title), copy_or_null(a, o->name), copy_or_null(a, o->filter)};
    dialog.state = PORTAL_ASKED;                                      // the answer may take a second when the portal has to be started first
    if (!ask_portal()) ask_without_portal();
    return true;
}

static void portal_took_the_question(const DBusMessage *m) {
    BusReader r = dbus_body(m);
    const char *handle = read_text_value(&r);                         // older portals choose the object themselves
    if (r.ok) dialog.request = str_dup(&dialog.arena, handle);
    dialog.state = PORTAL_SHOWS_IT;
}

void portal_lost(void) {
    if (dialog.state == PORTAL_ASKED || dialog.state == PORTAL_SHOWS_IT) dialog_closed(NULL);
}

// ---------------------------------------------------------------- notifications and links

bool notify(const char *title, const char *text) {
    DBus *bus = session_bus();
    if (!bus) return false;
    dbus_begin_call(bus, "org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications", "Notify", "susssasa{sv}i");
    put_text(&bus->out, "AsusDisplay");
    put_u32(&bus->out, 0);                                            // a new one, not a change to an old one
    put_text(&bus->out, desktop.app_id);                              // the icon's name in the theme
    put_text(&bus->out, title);
    put_text(&bus->out, text);
    put_u32(&bus->out, 0);                                            // no buttons
    BusArray hints = put_array(&bus->out, 8);
    put_entry_text(&bus->out, "desktop-entry", desktop.app_id);
    put_array_end(&bus->out, hints);
    put_i32(&bus->out, -1);                                           // shown as long as the desktop likes
    return dbus_send(bus) != 0;
}

bool open_url(const char *url) {
    if (!str_starts(url, "https://") && !str_starts(url, "http://")) return false;
    if (program_exists("xdg-open")) return proc_spawn((const char *const[]){"xdg-open", url, NULL}, NULL);
    DBus *bus = session_bus();
    if (!bus) return false;
    dbus_begin_call(bus, PORTAL, PORTAL_PATH, "org.freedesktop.portal.OpenURI", "OpenURI", "ssa{sv}");
    put_text(&bus->out, "");
    put_text(&bus->out, url);
    put_array_end(&bus->out, put_array(&bus->out, 8));
    return dbus_send(bus) != 0;
}

// ----------------------------------------------------------------

bool portal_message(DBus *bus, const DBusMessage *m) {
    (void)bus;
    if (m->kind == BUS_RETURN || m->kind == BUS_ERROR) {
        if (m->kind == BUS_RETURN && m->reply_to == scheme_request) use_scheme(dbus_body(m));
        if (dialog.state == PORTAL_ASKED && m->reply_to == dialog.call) {
            if (m->kind == BUS_RETURN) portal_took_the_question(m);
            else ask_without_portal();
        }
        return true;                                                  // answers to calls that we do not follow up
    }
    if (m->kind != BUS_SIGNAL) return false;
    const char *portal = dbus_new_owner(m, PORTAL);
    if (portal && !*portal) portal_lost();                            // it crashed, and its dialog with it
    bool shown = dialog.state == PORTAL_ASKED || dialog.state == PORTAL_SHOWS_IT;
    if (shown && str_eq(m->member, "Response") && str_eq(m->path, dialog.request)) dialog_answered(m);
    if (str_eq(m->interface, SETTINGS_INTERFACE) && str_eq(m->member, "SettingChanged")) {
        BusReader r = dbus_body(m);
        bool ours = str_eq(read_text_value(&r), APPEARANCE) && str_eq(read_text_value(&r), COLOR_SCHEME);
        if (ours) use_scheme(r);
    }
    return true;
}
