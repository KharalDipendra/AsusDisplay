// Whether the person prefers light or dark, which the portal knows and announces when it changes.
#include "session.h"
#include "base/text.h"

#define SETTINGS_INTERFACE "org.freedesktop.portal.Settings"
#define APPEARANCE_NAMESPACE "org.freedesktop.appearance"
#define COLOR_SCHEME_KEY "color-scheme"

void appearance_start(void) {
    DBus *bus = session_bus();
    buses.appearance.scheme = SCHEME_ANY;
    dbus_add_match(bus, "type='signal',interface='" SETTINGS_INTERFACE
                        "',member='SettingChanged',arg0='" APPEARANCE_NAMESPACE "'");
    // Not waited for: the first question may have to start the portal, which can take a second.
    dbus_begin_call(bus, PORTAL_NAME, PORTAL_PATH, SETTINGS_INTERFACE, "Read", "ss");
    put_text(&bus->out, APPEARANCE_NAMESPACE);
    put_text(&bus->out, COLOR_SCHEME_KEY);
    buses.appearance.question = dbus_send(bus);
}

bool appearance_prefers_dark(bool otherwise) {
    ColorScheme scheme = buses.appearance.scheme;
    return scheme == SCHEME_ANY ? otherwise : scheme == SCHEME_DARK;
}

static void use_scheme(BusReader value) {
    // The answer to "Read" has a variant inside a variant.
    while (reader_is(&value, "v"))
        value = read_variant(&value);
    if (!reader_is(&value, "u")) return;
    u32 number = read_u32(&value);
    if (!value.ok) return;
    bool before = desktop_prefers_dark();
    bool known = number == SCHEME_DARK || number == SCHEME_LIGHT;
    buses.appearance.scheme = known ? (ColorScheme)number : SCHEME_ANY;
    if (desktop_prefers_dark() != before) push_event((DesktopEvent){.kind = EV_THEME});
}

void appearance_answer(const DBusMessage *m) {
    if (m->kind == BUS_RETURN && m->reply_to == buses.appearance.question) use_scheme(dbus_body(m));
}

void appearance_signal(const DBusMessage *m) {
    if (!str_eq(m->interface, SETTINGS_INTERFACE) || !str_eq(m->member, "SettingChanged")) return;
    BusReader r = dbus_body(m);
    const char *namespace = read_text_value(&r), *key = read_text_value(&r);
    if (str_eq(namespace, APPEARANCE_NAMESPACE) && str_eq(key, COLOR_SCHEME_KEY)) use_scheme(r);
}
