// Opens the two message buses and finds out whom a message is for. The program works without
// either; then there is no tray, say.
#include "session.h"
#include "base/text.h"

Buses buses = {.session = {.fd = -1}, .system = {.fd = -1}};

DBus *session_bus(void) {
    return buses.session.fd >= 0 && !buses.session.failed ? &buses.session : NULL;
}

void buses_start(void) {
    if (dbus_open_session(&buses.session, NULL)) {
        appearance_start();
        file_dialog_start();
    }
    if (dbus_open_system(&buses.system, NULL))
        dbus_add_match(&buses.system, "type='signal',interface='org.freedesktop.login1.Manager',"
                                      "member='PrepareForSleep'");
}

void buses_stop(void) {
    dbus_close(&buses.session);
    dbus_close(&buses.system);
}

void buses_sockets(int fds[BUS_SOCKETS]) {
    fds[0] = buses.session.fd;
    fds[1] = buses.system.fd;
}

static void session_message(const DBusMessage *m) {
    switch (m->kind) {
    case BUS_CALL:
        if (!tray_call(m))
            dbus_reply_error(&buses.session, m, "org.freedesktop.DBus.Error.UnknownMethod",
                             "No such method");
        break;
    case BUS_RETURN:
    case BUS_ERROR:
        appearance_answer(m);
        file_dialog_answer(m);
        tray_answer(m);
        break;
    case BUS_SIGNAL:
        tray_signal(m);
        appearance_signal(m);
        file_dialog_signal(m);
        break;
    default: break;
    }
}

// The login manager says true before the computer sleeps and false when it is back.
static void system_message(const DBusMessage *m) {
    BusReader r = dbus_body(m);
    if (!str_eq(m->member, "PrepareForSleep") || !reader_is(&r, "b")) return;
    if (!read_u32(&r)) push_event((DesktopEvent){.kind = EV_RESUME});
}

void buses_read(void) {
    DBusMessage m;
    while (dbus_next(&buses.session, &m))
        session_message(&m);
    while (dbus_next(&buses.system, &m))
        system_message(&m);
    // A bus that is gone stays gone until the next login.
    if (buses.session.failed) {
        dbus_close(&buses.session);
        file_dialog_portal_lost();
    }
    if (buses.system.failed) dbus_close(&buses.system);
}
