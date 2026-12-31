// Small things that we ask of the desktop without waiting for an answer: notifications, and
// opening a link in the browser.
#include "session.h"
#include "base/process.h"
#include "base/text.h"

bool notify(const char *title, const char *text) {
    enum { NEW_ONE = 0, NO_BUTTONS = 0, AS_LONG_AS_USUAL = -1 };
    DBus *bus = session_bus();
    if (!bus) return false;
    BusWriter *w = &bus->out;
    dbus_begin_call(bus, "org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                    "org.freedesktop.Notifications", "Notify", "susssasa{sv}i");
    put_text(w, "AsusDisplay");
    put_u32(w, NEW_ONE);
    // The icon, by its name in the theme.
    put_text(w, desktop.app_id);
    put_text(w, title);
    put_text(w, text);
    put_u32(w, NO_BUTTONS);
    BusArray hints = put_array(w, 8);
    put_entry_text(w, "desktop-entry", desktop.app_id);
    put_array_end(w, hints);
    put_i32(w, AS_LONG_AS_USUAL);
    return dbus_send(bus) != 0;
}

static bool open_through_portal(const char *url) {
    DBus *bus = session_bus();
    if (!bus) return false;
    BusWriter *w = &bus->out;
    dbus_begin_call(bus, PORTAL_NAME, PORTAL_PATH, "org.freedesktop.portal.OpenURI", "OpenURI",
                    "ssa{sv}");
    // No parent window.
    put_text(w, "");
    put_text(w, url);
    BusArray no_options = put_array(w, 8);
    put_array_end(w, no_options);
    return dbus_send(bus) != 0;
}

bool open_url(const char *url) {
    if (!str_starts(url, "https://") && !str_starts(url, "http://")) return false;
    if (!program_exists("xdg-open")) return open_through_portal(url);
    return proc_spawn((const char *const[]){"xdg-open", url, NULL}, NULL);
}
