// There is no common way to ask on Linux, so the first one that answers is used from then on:
// xprintidle on X11, the screen saver service (KDE), GNOME's idle monitor, or the login manager.
#include "idle.h"
#include "base/clock.h"
#include "base/number.h"
#include "base/process.h"
#include "base/text.h"
#include "bus/dbus.h"

typedef enum {
    SOURCE_UNKNOWN,
    SOURCE_XPRINTIDLE,
    SOURCE_SCREENSAVER,
    SOURCE_GNOME,
    SOURCE_LOGIN,
    SOURCE_NONE,
} Source;

struct IdleWatch {
    Source source;
    // To the session bus, or to the system bus for the login manager.
    DBus bus;
    // When none answered: they are asked again then, in now_ms() terms. After logging in, this
    // program may be running before they are.
    u64 search_at;
};

// Nobody waits longer than this for one answer: the worker thread has monitors to look after.
enum { ANSWER_LIMIT_MS = 1000 };

// ---- xprintidle

static bool ask_xprintidle(u64 *ms) {
    static const char *const COMMAND[] = {"xprintidle", NULL};
    i64 number = -1;
    if (!program_exists(COMMAND[0])) return false;
    Arena t = {0};
    ProcResult r = proc_run(&t, COMMAND, ANSWER_LIMIT_MS);
    bool ok = r.code == 0 && parse_number(str_trim(&t, r.out), &number) && number >= 0;
    if (ok) *ms = (u64)number;
    arena_release(&t);
    return ok;
}

// ---- services on the session bus

// Some services count in 32 bits and some in 64.
static bool read_number(BusReader body, u64 *out) {
    if (reader_is(&body, "t"))
        *out = read_u64(&body);
    else if (reader_is(&body, "u"))
        *out = read_u32(&body);
    else
        return false;
    return body.ok;
}

static bool is_connected(const DBus *bus) {
    return bus->fd >= 0 && !bus->failed;
}

// `name` is both the service and its interface.
static bool ask_service(DBus *bus, const char *name, const char *path, const char *method,
                        u64 *ms) {
    if (!is_connected(bus)) {
        dbus_close(bus);
        if (!dbus_open_session(bus, NULL)) return false;
    }
    DBusMessage answer;
    dbus_begin_call(bus, name, path, name, method, "");
    if (!dbus_call(bus, ANSWER_LIMIT_MS, &answer, NULL)) return false;
    return read_number(dbus_body(&answer), ms);
}

// ---- the login manager, on the system bus

static bool session_property(DBus *bus, const char *name, DBusMessage *answer, BusReader *value) {
    const char *session = "/org/freedesktop/login1/session/self";
    dbus_begin_call(bus, "org.freedesktop.login1", session, "org.freedesktop.DBus.Properties",
                    "Get", "ss");
    put_text(&bus->out, "org.freedesktop.login1.Session");
    put_text(&bus->out, name);
    if (!dbus_call(bus, ANSWER_LIMIT_MS, answer, NULL)) return false;
    BusReader body = dbus_body(answer);
    *value = read_variant(&body);
    return value->ok;
}

// It only knows since when the session is idle, on the clock that now_us() reads too.
static bool ask_login_manager(DBus *bus, u64 *ms) {
    if (!is_connected(bus)) {
        dbus_close(bus);
        if (!dbus_open_system(bus, NULL)) return false;
    }
    DBusMessage answer;
    BusReader value;
    if (!session_property(bus, "IdleHint", &answer, &value)) return false;
    bool idle = read_u32(&value) != 0;
    if (!value.ok) return false;
    *ms = 0;
    if (!idle) return true;
    if (!session_property(bus, "IdleSinceHintMonotonic", &answer, &value)) return false;
    u64 since = read_u64(&value), now = now_us();
    if (!since) return false;
    if (now > since) *ms = (now - since) / 1000;
    return true;
}

// ---- choosing one

static bool ask(IdleWatch *w, u64 *ms) {
    switch (w->source) {
    case SOURCE_XPRINTIDLE: return ask_xprintidle(ms);
    case SOURCE_SCREENSAVER:
        return ask_service(&w->bus, "org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver",
                           "GetSessionIdleTime", ms);
    case SOURCE_GNOME:
        return ask_service(&w->bus, "org.gnome.Mutter.IdleMonitor",
                           "/org/gnome/Mutter/IdleMonitor/Core", "GetIdletime", ms);
    case SOURCE_LOGIN: return ask_login_manager(&w->bus, ms);
    case SOURCE_UNKNOWN:
    case SOURCE_NONE: break;
    }
    return false;
}

static bool find_source(IdleWatch *w, u64 *ms) {
    enum { PAUSE_MS = 60000 };
    for (w->source = SOURCE_XPRINTIDLE; w->source < SOURCE_NONE; w->source++) {
        if (w->source == SOURCE_LOGIN) dbus_close(&w->bus); // that one is on the other bus
        if (ask(w, ms)) return true;
    }
    dbus_close(&w->bus);
    w->search_at = now_ms() + PAUSE_MS;
    return false;
}

bool idle_time_ms(IdleWatch *w, u64 *out) {
    bool is_time = w->source == SOURCE_NONE && now_ms() >= w->search_at;
    return is_time || w->source == SOURCE_UNKNOWN ? find_source(w, out) : ask(w, out);
}

IdleWatch *idle_watch_start(Arena *a) {
    IdleWatch *w = NEW(a, IdleWatch);
    w->bus.fd = -1;
    return w;
}

void idle_watch_stop(IdleWatch *w) {
    dbus_close(&w->bus);
    w->source = SOURCE_UNKNOWN;
}
