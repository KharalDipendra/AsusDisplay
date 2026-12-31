// The two message buses: the session's for the tray, notifications, dialogs and the dark-mode
// preference, and the system's for sleep.
#include "base/text.h"
#include "desktop/desktop_linux.h"

static DBus session = {.fd = -1}, computer = {.fd = -1};

DBus *session_bus(void) {
    return session.fd >= 0 && !session.failed ? &session : NULL;
}

void bus_start(void) {
    if (dbus_open_session(&session, NULL)) portal_start();
    if (dbus_open_system(&computer, NULL))
        dbus_watch(
            &computer,
            "type='signal',interface='org.freedesktop.login1.Manager',member='PrepareForSleep'");
}
void bus_stop(void) {
    dbus_close(&session);
    dbus_close(&computer);
}

int bus_fds(int fds[2]) {
    int n = 0;
    if (session.fd >= 0) fds[n++] = session.fd;
    if (computer.fd >= 0) fds[n++] = computer.fd;
    return n;
}

static void sleep_message(const DBusMessage *m) {
    BusReader r = dbus_body(m);
    if (!str_eq(m->member, "PrepareForSleep") || !reader_is(&r, "b")) return;
    push_event((Event){.kind = read_u32(&r) ? EV_SLEEP : EV_RESUME});
}

void bus_read(void) {
    DBusMessage m;
    while (dbus_next(&session, &m)) {
        if (tray_message(&session, &m) || portal_message(&session, &m)) continue;
        dbus_reply_error(&session, &m, "org.freedesktop.DBus.Error.UnknownMethod",
                         "No such method");
    }
    while (dbus_next(&computer, &m))
        sleep_message(&m);
    if (session.failed) { // a bus that is gone stays gone until the next log-in
        dbus_close(&session);
        portal_lost();
    }
    if (computer.failed) dbus_close(&computer);
}
