// What the panel can read of the tray's two objects, the icon and its menu: their properties and
// their descriptions.
#include "session.h"
#include "base/text.h"

typedef enum {
    VALUE_TEXT,
    VALUE_OBJECT_PATH,
    VALUE_INT32,
    VALUE_UINT32,
    VALUE_FALSE,
    // These are looked up when asked for.
    VALUE_APP_ID,
    VALUE_TITLE,
    VALUE_ICONS,
    VALUE_NO_ICONS,
    VALUE_TOOLTIP,
    VALUE_NO_TEXTS,
} ValueKind;
typedef struct {
    const char *name;
    ValueKind kind;
    const char *text;
    int number;
} Property;

static const Property ITEM_PROPERTIES[] = {
    {.name = "Category", .kind = VALUE_TEXT, .text = "ApplicationStatus"},
    {.name = "Id", .kind = VALUE_APP_ID},
    {.name = "Title", .kind = VALUE_TITLE},
    {.name = "Status", .kind = VALUE_TEXT, .text = "Active"},
    {.name = "WindowId", .kind = VALUE_INT32, .number = 0},
    {.name = "IconThemePath", .kind = VALUE_TEXT, .text = ""},
    {.name = "IconName", .kind = VALUE_TEXT, .text = ""},
    {.name = "IconPixmap", .kind = VALUE_ICONS},
    {.name = "OverlayIconName", .kind = VALUE_TEXT, .text = ""},
    {.name = "OverlayIconPixmap", .kind = VALUE_NO_ICONS},
    {.name = "AttentionIconName", .kind = VALUE_TEXT, .text = ""},
    {.name = "AttentionIconPixmap", .kind = VALUE_NO_ICONS},
    {.name = "AttentionMovieName", .kind = VALUE_TEXT, .text = ""},
    {.name = "ToolTip", .kind = VALUE_TOOLTIP},
    {.name = "ItemIsMenu", .kind = VALUE_FALSE},
    {.name = "Menu", .kind = VALUE_OBJECT_PATH, .text = TRAY_MENU_PATH},
};

static const Property MENU_PROPERTIES[] = {
    {.name = "Version", .kind = VALUE_UINT32, .number = 3},
    {.name = "TextDirection", .kind = VALUE_TEXT, .text = "ltr"},
    {.name = "Status", .kind = VALUE_TEXT, .text = "normal"},
    {.name = "IconThemePath", .kind = VALUE_NO_TEXTS},
};

// ---- values

// Width, height and the pixels as bytes: alpha, red, green, blue.
static void put_icon(BusWriter *w, const TrayIcon *icon) {
    put_struct(w);
    put_i32(w, icon->size);
    put_i32(w, icon->size);
    BusArray bytes = put_array(w, 1);
    size_t pixels = (size_t)icon->size * (size_t)icon->size;
    u8 *to = bytes_room(w, pixels * 4);
    for (size_t i = 0; i < pixels; i++)
        for (int c = 0; c < 4; c++)
            *to++ = (u8)(icon->pixels[i] >> (24 - 8 * c));
    w->end += pixels * 4;
    put_array_end(w, bytes);
}

static void put_icons(BusWriter *w) {
    BusArray list = put_array(w, 8);
    for (size_t i = 0; i < COUNT(buses.tray.icons); i++)
        if (buses.tray.icons[i].pixels) put_icon(w, &buses.tray.icons[i]);
    put_array_end(w, list);
}

static void put_no_icons(BusWriter *w) {
    put_array_end(w, put_array(w, 8));
}

// Icon name, icons, first line and the rest.
static void put_tooltip(BusWriter *w) {
    put_struct(w);
    put_text(w, "video-display");
    put_no_icons(w);
    put_text(w, buses.tray.text.heading);
    put_text(w, buses.tray.text.text);
}

static void put_value(BusWriter *w, const Property *p) {
    switch (p->kind) {
    case VALUE_TEXT: put_variant_text(w, "s", p->text); break;
    case VALUE_OBJECT_PATH: put_variant_text(w, "o", p->text); break;
    case VALUE_INT32: put_variant_u32(w, "i", (u32)p->number); break;
    case VALUE_UINT32: put_variant_u32(w, "u", (u32)p->number); break;
    case VALUE_FALSE: put_variant_u32(w, "b", false); break;
    case VALUE_APP_ID: put_variant_text(w, "s", desktop.app_id); break;
    case VALUE_TITLE: put_variant_text(w, "s", buses.tray.text.title); break;
    case VALUE_ICONS:
        put_signature(w, "a(iiay)");
        put_icons(w);
        break;
    case VALUE_NO_ICONS:
        put_signature(w, "a(iiay)");
        put_no_icons(w);
        break;
    case VALUE_TOOLTIP:
        put_signature(w, "(sa(iiay)ss)");
        put_tooltip(w);
        break;
    case VALUE_NO_TEXTS:
        put_signature(w, "as");
        put_array_end(w, put_array(w, 4));
        break;
    }
}

// ---- org.freedesktop.DBus.Properties

static bool get_property(DBus *bus, const DBusMessage *m, const Property *all, size_t count) {
    BusReader r = dbus_body(m);
    // The interface: each object has only one.
    read_text_value(&r);
    const char *name = read_text_value(&r);
    for (size_t i = 0; r.ok && i < count; i++) {
        if (!str_eq(name, all[i].name)) continue;
        dbus_begin_reply(bus, m, "v");
        put_value(&bus->out, &all[i]);
        dbus_send(bus);
        return true;
    }
    return false;
}

static bool get_all_properties(DBus *bus, const DBusMessage *m, const Property *all, size_t count) {
    dbus_begin_reply(bus, m, "a{sv}");
    BusArray entries = put_array(&bus->out, 8);
    for (size_t i = 0; i < count; i++) {
        put_struct(&bus->out);
        put_text(&bus->out, all[i].name);
        put_value(&bus->out, &all[i]);
    }
    put_array_end(&bus->out, entries);
    dbus_send(bus);
    return true;
}

bool tray_properties_call(const DBusMessage *m) {
    DBus *bus = &buses.session;
    bool menu = str_eq(m->path, TRAY_MENU_PATH);
    const Property *all = menu ? MENU_PROPERTIES : ITEM_PROPERTIES;
    size_t count = menu ? COUNT(MENU_PROPERTIES) : COUNT(ITEM_PROPERTIES);
    if (str_eq(m->member, "Get")) return get_property(bus, m, all, count);
    if (str_eq(m->member, "GetAll")) return get_all_properties(bus, m, all, count);
    return false;
}

// ---- org.freedesktop.DBus.Introspectable

// clang-format off
static const char ITEM_DESCRIPTION[] =
    "<node><interface name=\"org.kde.StatusNotifierItem\">"
    "<property name=\"Category\" type=\"s\" access=\"read\"/><property name=\"Id\" type=\"s\" access=\"read\"/>"
    "<property name=\"Title\" type=\"s\" access=\"read\"/><property name=\"Status\" type=\"s\" access=\"read\"/>"
    "<property name=\"WindowId\" type=\"i\" access=\"read\"/><property name=\"IconName\" type=\"s\" access=\"read\"/>"
    "<property name=\"IconPixmap\" type=\"a(iiay)\" access=\"read\"/><property name=\"ToolTip\" type=\"(sa(iiay)ss)\" access=\"read\"/>"
    "<property name=\"ItemIsMenu\" type=\"b\" access=\"read\"/><property name=\"Menu\" type=\"o\" access=\"read\"/>"
    "<method name=\"Activate\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/></method>"
    "<method name=\"SecondaryActivate\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/></method>"
    "<method name=\"Scroll\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/></method>"
    "<signal name=\"NewTitle\"/><signal name=\"NewIcon\"/><signal name=\"NewToolTip\"/></interface></node>";
static const char MENU_DESCRIPTION[] =
    "<node><interface name=\"com.canonical.dbusmenu\">"
    "<property name=\"Version\" type=\"u\" access=\"read\"/><property name=\"Status\" type=\"s\" access=\"read\"/>"
    "<method name=\"GetLayout\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/>"
    "<arg type=\"u\" direction=\"out\"/><arg type=\"(ia{sv}av)\" direction=\"out\"/></method>"
    "<method name=\"GetGroupProperties\"><arg type=\"ai\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/><arg type=\"a(ia{sv})\" direction=\"out\"/></method>"
    "<method name=\"Event\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"in\"/><arg type=\"u\" direction=\"in\"/></method>"
    "<method name=\"AboutToShow\"><arg type=\"i\" direction=\"in\"/><arg type=\"b\" direction=\"out\"/></method>"
    "<signal name=\"LayoutUpdated\"><arg type=\"u\"/><arg type=\"i\"/></signal></interface></node>";
// clang-format on

bool tray_introspect_call(const DBusMessage *m) {
    DBus *bus = &buses.session;
    dbus_begin_reply(bus, m, "s");
    put_text(&bus->out, str_eq(m->path, TRAY_MENU_PATH) ? MENU_DESCRIPTION : ITEM_DESCRIPTION);
    dbus_send(bus);
    return true;
}
