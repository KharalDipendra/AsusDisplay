// Opening a link in the browser.
#include "session.h"
#include "base/process.h"
#include "base/text.h"
#include "../links.h"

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
