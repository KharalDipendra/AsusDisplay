// How long nobody has touched the keyboard or the mouse. There is no common way to ask on Linux, so the first one that
// answers is used from then on: xprintidle on X11, the screen saver service (KDE), GNOME's idle monitor, or the login manager.
#include "dbus.h"
#include "worker.h"

typedef enum { SOURCE_UNKNOWN, SOURCE_XPRINTIDLE, SOURCE_SCREENSAVER, SOURCE_GNOME, SOURCE_LOGIN, SOURCE_NONE } Source;
enum { ANSWER_LIMIT_MS = 1000 };

static Source source;
static DBus bus = {.fd = -1};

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

// dbus.h reads no 64-bit numbers; nothing else in the app needs them. They are aligned from the start of the body.
static bool read_u64(const BusReader *r, u64 *out) {
    size_t at = ((size_t)(r->at - r->start) + 7) & ~(size_t)7;
    if (!reader_is(r, "t") || at + 8 > (size_t)(r->end - r->start)) return false;
    memcpy(out, r->start + at, 8);
    return true;
}
static bool read_number(const BusReader *body, u64 *out) {
    BusReader r = *body;
    if (reader_is(&r, "t")) return read_u64(&r, out);
    if (!reader_is(&r, "u")) return false;
    *out = read_u32(&r);
    return r.ok;
}

static bool on_bus(bool system) {
    if (bus.fd >= 0 && !bus.failed) return true;
    dbus_close(&bus);
    return system ? dbus_open_system(&bus, NULL) : dbus_open_session(&bus, NULL);
}

static bool ask_service(const char *name, const char *path, const char *method, u64 *ms) {
    DBusMessage answer;
    if (!on_bus(false)) return false;
    dbus_begin_call(&bus, name, path, name, method, "");
    if (!dbus_call(&bus, ANSWER_LIMIT_MS, &answer, NULL)) return false;
    BusReader body = dbus_body(&answer);
    return read_number(&body, ms);
}

static bool session_property(const char *name, DBusMessage *answer, BusReader *value) {
    const char *session = "/org/freedesktop/login1/session/self";
    dbus_begin_call(&bus, "org.freedesktop.login1", session, "org.freedesktop.DBus.Properties", "Get", "ss");
    put_text(&bus.out, "org.freedesktop.login1.Session");
    put_text(&bus.out, name);
    if (!dbus_call(&bus, ANSWER_LIMIT_MS, answer, NULL)) return false;
    BusReader body = dbus_body(answer);
    *value = read_variant(&body);
    return value->ok;
}

// The login manager only knows since when the session is idle, on the clock that now_us() reads too.
static bool ask_login_manager(u64 *ms) {
    DBusMessage answer;
    BusReader value;
    u64 since = 0;
    if (!on_bus(true) || !session_property("IdleHint", &answer, &value)) return false;
    bool idle = read_u32(&value) != 0;
    if (!value.ok) return false;
    *ms = 0;
    if (!idle) return true;
    if (!session_property("IdleSinceHintMonotonic", &answer, &value) || !read_u64(&value, &since) || !since) return false;
    u64 now = now_us();
    *ms = now > since ? (now - since) / 1000 : 0;
    return true;
}

static bool ask(Source s, u64 *ms) {
    switch (s) {
    case SOURCE_XPRINTIDLE: return ask_xprintidle(ms);
    case SOURCE_SCREENSAVER: return ask_service("org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver", "GetSessionIdleTime", ms);
    case SOURCE_GNOME: return ask_service("org.gnome.Mutter.IdleMonitor", "/org/gnome/Mutter/IdleMonitor/Core", "GetIdletime", ms);
    case SOURCE_LOGIN: return ask_login_manager(ms);
    default: return false;
    }
}

bool idle_time_ms(u64 *out) {
    if (source != SOURCE_UNKNOWN) return ask(source, out);
    for (Source s = SOURCE_XPRINTIDLE; s < SOURCE_NONE; s++) {
        if (s == SOURCE_LOGIN) dbus_close(&bus);  // that one is on the other bus
        source = s;
        if (ask(s, out)) return true;
    }
    source = SOURCE_NONE;
    dbus_close(&bus);
    return false;
}

void idle_end(void) {
    dbus_close(&bus);
    source = SOURCE_UNKNOWN;
}
