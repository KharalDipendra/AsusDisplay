// What the desktop does for us over the session bus: notifications, the light or dark preference, file dialogs and opening links.
#include "desktop_linux.h"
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

static struct { bool open, chosen; char request[256]; char uri[4096]; } dialog;

static void dialog_answered(const DBusMessage *m) {
    BusReader r = dbus_body(m);
    u32 result = read_u32(&r);
    BusReader entries = read_array(&r);
    dialog.open = false;
    while (read_item(&entries)) {
        read_struct(&entries);
        const char *key = read_text_value(&entries);
        BusReader value = read_variant(&entries);
        if (result || !str_eq(key, "uris") || !reader_is(&value, "as")) continue;
        BusReader uris = read_array(&value);
        if (!read_item(&uris)) continue;
        copy_text(dialog.uri, sizeof dialog.uri, read_text_value(&uris));
        dialog.chosen = uris.ok;
    }
}

static char *path_from_uri(Arena *a, const char *uri) {
    const char *path = str_starts(uri, "file://") ? strchr(uri + 7, '/') : NULL;  // past a host name
    return path ? percent_decode(a, path) : NULL;
}

typedef struct { bool save, folder; const char *title, *name, *filter; } DialogOptions;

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

// Asks the portal to open the dialog. The answer comes later as a signal from a path that we can work out beforehand.
static bool ask_portal(Arena *a, const Window *w, DialogOptions o) {
    static u32 number;
    DBus *bus = session_bus();
    if (!bus) return false;
    const char *token = str_fmt(a, "asusdisplay%u", ++number), *sender = str_replace(a, bus->name + 1, ".", "_");
    snprintf(dialog.request, sizeof dialog.request, "%s/request/%s/%s", PORTAL_PATH, sender, token);
    dbus_watch(bus, str_fmt(a, "type='signal',interface='org.freedesktop.portal.Request',member='Response',path='%s'", dialog.request));
    dbus_begin_call(bus, PORTAL, PORTAL_PATH, "org.freedesktop.portal.FileChooser", o.save ? "SaveFile" : "OpenFile", "ssa{sv}");
    put_text(&bus->out, w && w->id ? str_fmt(a, "x11:%x", w->id) : "");
    put_text(&bus->out, o.title);
    BusArray options = put_array(&bus->out, 8);
    put_entry_text(&bus->out, "handle_token", token);
    put_entry_u32(&bus->out, "modal", "b", true);
    if (o.folder) put_entry_u32(&bus->out, "directory", "b", true);
    if (o.name) put_entry_text(&bus->out, "current_name", o.name);
    if (o.filter) put_filter(&bus->out, a, o.filter);
    put_array_end(&bus->out, options);
    enum { PORTAL_START_MS = 10000 };
    DBusMessage answer;
    dialog.open = true;
    dialog.chosen = false;
    if (dbus_call(bus, PORTAL_START_MS, &answer, NULL)) {
        BusReader r = dbus_body(&answer);
        const char *handle = read_text_value(&r);                     // older portals choose the path themselves
        if (r.ok && !str_eq(handle, dialog.request)) {
            copy_text(dialog.request, sizeof dialog.request, handle);
            dbus_watch(bus, str_fmt(a, "type='signal',interface='org.freedesktop.portal.Request',member='Response',path='%s'", handle));
        }
        return true;
    }
    return dialog.open = false;
}

// Without a portal: a small program that shows the dialog and prints the path. It runs on a thread, so that our window stays alive.
typedef struct { Arena arena; const char *argv[10]; ProcResult result; atomic_bool done; } DialogProgram;

static void run_dialog_program(void *arg) {
    DialogProgram *p = arg;
    p->result = proc_run(&p->arena, p->argv, 0);
    atomic_store(&p->done, true);
    desktop_wake();
}

static bool choose_program(DialogProgram *p, DialogOptions o) {
    Arena *a = &p->arena;
    const char *session = getenv("XDG_CURRENT_DESKTOP"), *pattern = o.filter ? str_fmt(a, "*.%s", o.filter) : "*", *name = o.name ? o.name : "";
    bool kde = program_exists("kdialog") && ((session && strstr(session, "KDE")) || !program_exists("zenity"));
    if (!kde && !program_exists("zenity")) return false;
    int n = 0;
    p->argv[n++] = kde ? "kdialog" : "zenity";
    if (kde) {
        p->argv[n++] = "--title";
        p->argv[n++] = o.title;
        p->argv[n++] = o.save ? "--getsavefilename" : o.folder ? "--getexistingdirectory" : "--getopenfilename";
        p->argv[n++] = o.save && *name ? name : ".";
        if (!o.folder) p->argv[n++] = pattern;
    } else {
        p->argv[n++] = "--file-selection";
        p->argv[n++] = str_fmt(a, "--title=%s", o.title);
        p->argv[n++] = str_fmt(a, "--file-filter=%s", pattern);
        if (o.folder) p->argv[n++] = "--directory";
        if (o.save) p->argv[n++] = "--save";
        if (o.save) p->argv[n++] = "--confirm-overwrite";
        if (o.save) p->argv[n++] = str_fmt(a, "--filename=%s", name);
    }
    return true;
}

static char *ask_program(Arena *a, DialogOptions o) {
    static DialogProgram p;
    Thread thread;
    p = (DialogProgram){0};
    char *path = NULL;
    if (choose_program(&p, o) && thread_start(&thread, run_dialog_program, &p)) {
        while (!atomic_load(&p.done)) if (!pump_events(-1) && display_gone()) break;
        thread_join(thread);
        char *text = p.result.code == 0 && p.result.out ? p.result.out : NULL;
        if (text) text[strcspn(text, "\r\n")] = 0;
        if (text && *text) path = str_dup(a, text);
    }
    arena_release(&p.arena);
    return path;
}

static char *run_dialog(Arena *a, const Window *w, DialogOptions o) {
    Arena scratch = {0};
    char *path = NULL;
    ignore_input(true);
    if (ask_portal(&scratch, w, o)) {
        while (dialog.open && !display_gone() && session_bus() && !event_waiting(EV_QUIT)) pump_events(-1);
        if (dialog.chosen) path = path_from_uri(a, dialog.uri);
    } else {
        path = ask_program(a, o);
    }
    dialog.open = false;
    ignore_input(false);
    arena_release(&scratch);
    return path;
}

char *dialog_open_folder(Arena *a, Window *w, const char *title) {
    return run_dialog(a, w, (DialogOptions){.folder = true, .title = title});
}
char *dialog_open_file(Arena *a, Window *w, const char *title, const char *filter) {
    return run_dialog(a, w, (DialogOptions){.title = title, .filter = filter});
}
char *dialog_save_file(Arena *a, Window *w, const char *title, const char *name, const char *filter) {
    return run_dialog(a, w, (DialogOptions){.save = true, .title = title, .name = name, .filter = filter});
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
        return true;                                                  // answers to calls that we do not follow up
    }
    if (m->kind != BUS_SIGNAL) return false;
    const char *portal = dbus_new_owner(m, PORTAL);
    if (portal && !*portal) dialog.open = false;                      // it crashed, and its dialog with it
    if (str_eq(m->member, "Response") && dialog.open && str_eq(m->path, dialog.request)) dialog_answered(m);
    if (str_eq(m->interface, SETTINGS_INTERFACE) && str_eq(m->member, "SettingChanged")) {
        BusReader r = dbus_body(m);
        bool ours = str_eq(read_text_value(&r), APPEARANCE) && str_eq(read_text_value(&r), COLOR_SCHEME);
        if (ours) use_scheme(r);
    }
    return true;
}
