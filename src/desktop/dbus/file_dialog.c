// File dialogs. The desktop's portal shows one, returns an object for it at once and sends the
// answer later as that object's signal. Without a portal a program shows it, see dialog_program.c.
#include "session.h"
#include "base/text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void file_dialog_start(void) {
    DBus *bus = session_bus();
    dbus_add_match(bus, "type='signal',interface='org.freedesktop.portal.Request',"
                        "member='Response'");
    dbus_watch_owner(bus, PORTAL_NAME);
}

void file_dialog_closed(char *path) {
    buses.dialog.state = DIALOG_CLOSED;
    buses.dialog.path = path;
    push_event((DesktopEvent){.kind = EV_DIALOG});
}

const char *dialog_path(void) {
    return buses.dialog.path;
}

// ---- asking the portal

// The option "filters" is a list of names, each with patterns.
static void put_filter(BusWriter *w, Arena *a, const char *extension) {
    enum { FILE_NAME_PATTERN = 0 };
    const char *pattern = str_fmt(a, "*.%s", extension);
    put_struct(w);
    put_text(w, "filters");
    put_signature(w, "a(sa(us))");
    BusArray filters = put_array(w, 8);
    put_struct(w);
    put_text(w, pattern);
    BusArray patterns = put_array(w, 8);
    put_struct(w);
    put_u32(w, FILE_NAME_PATTERN);
    put_text(w, pattern);
    put_array_end(w, patterns);
    put_array_end(w, filters);
}

// File names go as bytes with a NUL at the end, because they need not be UTF-8.
static void put_folder(BusWriter *w, const char *folder) {
    put_struct(w);
    put_text(w, "current_folder");
    put_signature(w, "ay");
    BusArray bytes = put_array(w, 1);
    bytes_put(w, folder, strlen(folder) + 1);
    put_array_end(w, bytes);
}

static void put_dialog_options(BusWriter *w, Arena *a, const DialogOptions *o, const char *token) {
    const char *home = getenv("HOME");
    BusArray options = put_array(w, 8);
    put_entry_text(w, "handle_token", token);
    put_entry_u32(w, "modal", "b", true);
    if (o->kind == DIALOG_OPEN_FOLDER) put_entry_u32(w, "directory", "b", true);
    if (o->name) put_entry_text(w, "current_name", o->name);
    if (o->kind == DIALOG_SAVE_FILE && !str_empty(home)) put_folder(w, home);
    if (o->filter) put_filter(w, a, o->filter);
    put_array_end(w, options);
}

// The object that will send the answer is named after us and our token. We have to know it before
// the portal says so, because the answer may come first.
static const char *request_path(Arena *a, const DBus *bus, const char *token) {
    // Without the colon that it starts with.
    const char *sender = str_replace(a, bus->name + 1, ".", "_");
    return str_fmt(a, "%s/request/%s/%s", PORTAL_PATH, sender, token);
}

static bool ask_portal(void) {
    DBus *bus = session_bus();
    if (!bus) return false;
    FileDialog *d = &buses.dialog;
    const char *token = str_fmt(&d->arena, "asusdisplay%u", ++d->count);
    d->request = request_path(&d->arena, bus, token);

    char parent[32] = "";
    const void *window = window_native(&desktop.window);
    if (window) snprintf(parent, sizeof parent, "x11:%x", (unsigned)(uintptr_t)window);
    dbus_begin_call(bus, PORTAL_NAME, PORTAL_PATH, "org.freedesktop.portal.FileChooser",
                    d->wanted.kind == DIALOG_SAVE_FILE ? "SaveFile" : "OpenFile", "ssa{sv}");
    put_text(&bus->out, parent);
    put_text(&bus->out, d->wanted.title);
    put_dialog_options(&bus->out, &d->arena, &d->wanted, token);
    d->question = dbus_send(bus);
    return d->question != 0;
}

static void ask_without_portal(void) {
    if (!dialog_program_start()) file_dialog_closed(NULL);
}

static char *copy_or_null(Arena *a, const char *text) {
    return text ? str_dup(a, text) : NULL;
}

bool dialog_open(const DialogOptions *o) {
    FileDialog *d = &buses.dialog;
    if (d->state != DIALOG_CLOSED) return false;
    arena_reset(&d->arena);
    d->path = NULL;
    d->wanted = (DialogOptions){.kind = o->kind,
                                .title = copy_or_null(&d->arena, o->title),
                                .name = copy_or_null(&d->arena, o->name),
                                .filter = copy_or_null(&d->arena, o->filter)};
    // Its answer may take a second when the portal has to be started first.
    d->state = PORTAL_ASKED;
    if (!ask_portal()) ask_without_portal();
    return true;
}

// ---- what comes back

void file_dialog_answer(const DBusMessage *m) {
    FileDialog *d = &buses.dialog;
    if (d->state != PORTAL_ASKED || m->reply_to != d->question) return;
    if (m->kind == BUS_ERROR) {
        ask_without_portal();
        return;
    }
    // Older portals choose the object themselves.
    BusReader r = dbus_body(m);
    const char *request = read_text_value(&r);
    if (r.ok) d->request = str_dup(&d->arena, request);
    d->state = PORTAL_SHOWS_IT;
}

static bool portal_is_busy(void) {
    return buses.dialog.state == PORTAL_ASKED || buses.dialog.state == PORTAL_SHOWS_IT;
}

void file_dialog_portal_lost(void) {
    if (portal_is_busy()) file_dialog_closed(NULL);
}

// NULL when it isn't the address of a file. There may be a host's name before the path.
static char *path_from_uri(Arena *a, const char *uri) {
    static const char FILE_URI[] = "file://";
    const char *path = str_starts(uri, FILE_URI) ? strchr(uri + strlen(FILE_URI), '/') : NULL;
    return path ? percent_decode(a, path) : NULL;
}

// Response: whether it went well, and a dictionary with what was chosen.
static void take_response(const DBusMessage *m) {
    enum { SUCCESS = 0 };
    BusReader r = dbus_body(m);
    char *path = NULL;
    u32 response = read_u32(&r);
    BusReader results = read_array(&r);
    while (read_item(&results)) {
        read_struct(&results);
        const char *key = read_text_value(&results);
        BusReader value = read_variant(&results);
        if (response != SUCCESS || !str_eq(key, "uris") || !reader_is(&value, "as")) continue;
        BusReader uris = read_array(&value);
        if (read_item(&uris)) path = path_from_uri(&buses.dialog.arena, read_text_value(&uris));
    }
    file_dialog_closed(path);
}

void file_dialog_signal(const DBusMessage *m) {
    // It crashed, and its dialog went with it.
    const char *portal = dbus_new_owner(m, PORTAL_NAME);
    if (portal && !*portal) file_dialog_portal_lost();
    if (portal_is_busy() && str_eq(m->member, "Response") && str_eq(m->path, buses.dialog.request))
        take_response(m);
}
