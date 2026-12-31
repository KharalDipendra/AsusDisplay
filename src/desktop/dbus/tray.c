// The tray icon as desktops want it: we publish a StatusNotifierItem and a com.canonical.dbusmenu
// on the session bus, and the panel reads both and calls us back.
#include "base/text.h"
#include "desktop/desktop_linux.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char ITEM_PATH[] = "/StatusNotifierItem", MENU_PATH[] = "/MenuBar";
static const char ITEM_INTERFACE[] = "org.kde.StatusNotifierItem",
                  MENU_INTERFACE[] = "com.canonical.dbusmenu";
static const char PROPERTIES_INTERFACE[] = "org.freedesktop.DBus.Properties";
static const char WATCHER[] = "org.kde.StatusNotifierWatcher";

typedef struct {
    u32 *pixels;
    int size;
} Icon;
static struct {
    Arena arena; // owns everything below
    bool shown;
    Icon icons[2];
    TrayText text;
    TrayItem *items;
    size_t count;
    u32 revision;
} tray;

// ---- the menu

// The panel's number for an item is its place in the list plus one; 0 is the menu itself.
static int depth_of(size_t number) {
    return number ? tray.items[number - 1].depth : -1;
}
static bool has_children(size_t number) {
    return number < tray.count && depth_of(number + 1) > depth_of(number);
}

static void put_properties(BusWriter *w, size_t number) {
    BusArray entries = put_array(w, 8);
    if (has_children(number)) put_entry_text(w, "children-display", "submenu");
    if (number) {
        const TrayItem *item = &tray.items[number - 1];
        TrayMark mark = item->mark ? item->mark : item->checked ? MARK_CHECK : MARK_NONE;
        Arena a = {0};
        if (item->separator)
            put_entry_text(w, "type", "separator");
        else
            put_entry_text(w, "label",
                           str_replace(&a, item->label, "_",
                                       "__")); // a single one would mark a shortcut letter
        if (item->disabled) put_entry_u32(w, "enabled", "b", false);
        if (mark) {
            put_entry_text(w, "toggle-type", mark == MARK_RADIO ? "radio" : "checkmark");
            put_entry_u32(w, "toggle-state", "i", item->checked);
        }
        arena_release(&a);
    }
    put_array_end(w, entries);
}

// One item as (ia{sv}av): number, properties, children. `levels` limits how deep to go; negative
// means all the way.
static void put_layout(BusWriter *w, size_t number, int levels) {
    put_struct(w);
    put_u32(w, (u32)number);
    put_properties(w, number);
    BusArray children = put_array(w, 1);
    for (size_t i = number + 1; levels && i <= tray.count && depth_of(i) > depth_of(number); i++) {
        bool direct = i == number + 1 || depth_of(i) <= depth_of(number + 1);
        if (!direct) continue;
        put_signature(w, "(ia{sv}av)");
        put_layout(w, i, levels - 1);
    }
    put_array_end(w, children);
}

static void menu_event(BusReader *r) {
    u32 number = read_u32(r);
    const char *kind = read_text_value(r);
    read_variant(r);
    read_u32(r);
    if (!r->ok || !number || number > tray.count || !str_eq(kind, "clicked")) return;
    const TrayItem *item = &tray.items[number - 1];
    if (!item->disabled && !item->separator)
        push_event((Event){.kind = EV_TRAY_MENU, .id = item->id});
}

static void get_group_properties(DBus *bus, const DBusMessage *m, BusReader *r) {
    enum { MOST = 4096 }; // of any use; a wrong question must not make a huge answer
    BusReader numbers = read_array(r);
    dbus_begin_reply(bus, m, "a(ia{sv})");
    BusArray list = put_array(&bus->out, 8);
    bool any = false;
    for (int left = MOST; left && read_item(&numbers); left--) {
        u32 number = read_u32(&numbers);
        any = true;
        if (number > tray.count) continue;
        put_struct(&bus->out);
        put_u32(&bus->out, number);
        put_properties(&bus->out, number);
    }
    for (size_t i = 0; !any && i <= tray.count; i++) { // no numbers at all means every item
        put_struct(&bus->out);
        put_u32(&bus->out, (u32)i);
        put_properties(&bus->out, i);
    }
    put_array_end(&bus->out, list);
    dbus_send(bus);
}

static bool menu_call(DBus *bus, const DBusMessage *m) {
    BusReader r = dbus_body(m);
    if (str_eq(m->member, "GetLayout")) {
        u32 number = read_u32(&r);
        int levels = (int)read_u32(&r);
        if (!r.ok || number > tray.count) return false;
        dbus_begin_reply(bus, m, "u(ia{sv}av)");
        put_u32(&bus->out, tray.revision);
        put_layout(&bus->out, number, levels);
    } else if (str_eq(m->member, "GetGroupProperties")) {
        get_group_properties(bus, m, &r);
        return true;
    } else if (str_eq(m->member, "Event")) {
        menu_event(&r);
        dbus_begin_reply(bus, m, "");
    } else if (str_eq(m->member, "EventGroup")) {
        BusReader events = read_array(&r);
        while (read_item(&events) && read_struct(&events))
            menu_event(&events);
        dbus_begin_reply(bus, m, "ai");
        put_u32(&bus->out, 0);
    } else if (str_eq(m->member, "AboutToShow")) {
        dbus_begin_reply(bus, m, "b");
        put_bool(&bus->out, false);
    } else if (str_eq(m->member, "AboutToShowGroup")) {
        dbus_begin_reply(bus, m, "aiai");
        put_u32(&bus->out, 0);
        put_u32(&bus->out, 0);
    } else {
        return false;
    }
    if (m->wants_reply) dbus_send(bus);
    return true;
}

// ---- the icon

static void put_icons(BusWriter *w) {
    BusArray list = put_array(w, 8);
    for (size_t i = 0; i < COUNT(tray.icons); i++) {
        const Icon *icon = &tray.icons[i];
        if (!icon->pixels) continue;
        put_struct(w);
        put_i32(w, icon->size);
        put_i32(w, icon->size);
        BusArray bytes = put_array(w, 1);
        for (int p = 0; p < icon->size * icon->size; p++)
            for (int shift = 24; shift >= 0; shift -= 8)
                put_byte(w, (u8)(icon->pixels[p] >> shift));
        put_array_end(w, bytes);
    }
    put_array_end(w, list);
}
static void put_no_icons(BusWriter *w) {
    put_array_end(w, put_array(w, 8));
}

static const char *const ITEM_PROPERTIES[] = {"Category",
                                              "Id",
                                              "Title",
                                              "Status",
                                              "WindowId",
                                              "IconThemePath",
                                              "IconName",
                                              "IconPixmap",
                                              "OverlayIconName",
                                              "OverlayIconPixmap",
                                              "AttentionIconName",
                                              "AttentionIconPixmap",
                                              "AttentionMovieName",
                                              "ToolTip",
                                              "ItemIsMenu",
                                              "Menu"};
static const char *const MENU_PROPERTIES[] = {"Version", "TextDirection", "Status",
                                              "IconThemePath"};

// The properties that are plain text. NULL for any other.
static const char *item_text(const char *name) {
    if (str_eq(name, "Category")) return "ApplicationStatus";
    if (str_eq(name, "Id")) return desktop.app_id;
    if (str_eq(name, "Title")) return tray.text.title;
    if (str_eq(name, "Status")) return "Active";
    return str_ends(name, "Name") || str_eq(name, "IconThemePath") ? "" : NULL;
}

// Writes the value as a variant. False for a name we do not know.
static bool put_item_property(BusWriter *w, const char *name) {
    const char *text = item_text(name);
    if (text) {
        put_variant_text(w, "s", text);
    } else if (str_eq(name, "WindowId")) {
        put_variant_u32(w, "i", 0);
    } else if (str_eq(name, "ItemIsMenu")) {
        put_variant_u32(w, "b", false);
    } else if (str_eq(name, "Menu")) {
        put_variant_text(w, "o", MENU_PATH);
    } else if (str_ends(name, "IconPixmap")) {
        put_signature(w, "a(iiay)");
        if (str_eq(name, "IconPixmap"))
            put_icons(w);
        else
            put_no_icons(w);
    } else if (str_eq(name, "ToolTip")) {
        put_signature(w, "(sa(iiay)ss)");
        put_struct(w);
        put_text(w, "video-display");
        put_no_icons(w);
        put_text(w, tray.text.heading);
        put_text(w, tray.text.text);
    } else {
        return false;
    }
    return true;
}
static bool put_menu_property(BusWriter *w, const char *name) {
    if (str_eq(name, "Version"))
        put_variant_u32(w, "u", 3);
    else if (str_eq(name, "TextDirection"))
        put_variant_text(w, "s", "ltr");
    else if (str_eq(name, "Status"))
        put_variant_text(w, "s", "normal");
    else if (str_eq(name, "IconThemePath"))
        put_signature(w, "as"), put_u32(w, 0);
    else
        return false;
    return true;
}

static bool item_call(const DBusMessage *m) {
    BusReader r = dbus_body(m);
    if (str_eq(m->member, "Activate")) {
        push_event((Event){.kind = EV_TRAY_CLICK});
    } else if (str_eq(m->member, "Scroll")) {
        i32 delta = (i32)read_u32(&r);
        if (r.ok && delta) push_event((Event){.kind = EV_TRAY_SCROLL, .dy = delta > 0 ? 1 : -1});
    } else if (str_eq(m->member, "ProvideXdgActivationToken")) { // comes right before the click
        copy_text(desktop.activation_token, sizeof desktop.activation_token, read_text_value(&r));
    } else {
        return str_eq(m->member, "SecondaryActivate") || str_eq(m->member, "ContextMenu");
    }
    return true;
}

// ---- answering the panel

static bool properties_call(DBus *bus, const DBusMessage *m, bool menu) {
    bool (*const put)(BusWriter *, const char *) = menu ? put_menu_property : put_item_property;
    const char *const *names = menu ? MENU_PROPERTIES : ITEM_PROPERTIES;
    size_t count = menu ? COUNT(MENU_PROPERTIES) : COUNT(ITEM_PROPERTIES);
    BusReader r = dbus_body(m);
    if (str_eq(m->member, "Get")) {
        read_text_value(&r); // the interface: each path has only one
        const char *name = read_text_value(&r);
        dbus_begin_reply(bus, m, "v");
        if (!r.ok || !put(&bus->out, name)) return false;
    } else if (str_eq(m->member, "GetAll")) {
        dbus_begin_reply(bus, m, "a{sv}");
        BusArray entries = put_array(&bus->out, 8);
        for (size_t i = 0; i < count; i++) {
            put_struct(&bus->out);
            put_text(&bus->out, names[i]);
            put(&bus->out, names[i]);
        }
        put_array_end(&bus->out, entries);
    } else {
        return false;
    }
    dbus_send(bus);
    return true;
}

static const char INTROSPECT_ITEM[] =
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
static const char INTROSPECT_MENU[] =
    "<node><interface name=\"com.canonical.dbusmenu\">"
    "<property name=\"Version\" type=\"u\" access=\"read\"/><property name=\"Status\" type=\"s\" access=\"read\"/>"
    "<method name=\"GetLayout\"><arg type=\"i\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/>"
    "<arg type=\"u\" direction=\"out\"/><arg type=\"(ia{sv}av)\" direction=\"out\"/></method>"
    "<method name=\"GetGroupProperties\"><arg type=\"ai\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/><arg type=\"a(ia{sv})\" direction=\"out\"/></method>"
    "<method name=\"Event\"><arg type=\"i\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/><arg type=\"v\" direction=\"in\"/><arg type=\"u\" direction=\"in\"/></method>"
    "<method name=\"AboutToShow\"><arg type=\"i\" direction=\"in\"/><arg type=\"b\" direction=\"out\"/></method>"
    "<signal name=\"LayoutUpdated\"><arg type=\"u\"/><arg type=\"i\"/></signal></interface></node>";

static void put_own_name(BusWriter *w) {
    char name[64];
    snprintf(name, sizeof name, "%s-%d-1", ITEM_INTERFACE, (int)getpid());
    put_text(w, name);
}

static void register_item(DBus *bus) {
    dbus_begin_call(bus, WATCHER, "/StatusNotifierWatcher", WATCHER, "RegisterStatusNotifierItem",
                    "s");
    put_own_name(&bus->out);
    dbus_send(bus);
}

// The panel may start after us or be restarted: we register again whenever a new one takes the
// name.
static bool watcher_changed(DBus *bus, const DBusMessage *m) {
    const char *owner = dbus_new_owner(m, WATCHER);
    if (owner && *owner && tray.shown) register_item(bus);
    return owner != NULL;
}

bool tray_message(DBus *bus, const DBusMessage *m) {
    if (watcher_changed(bus, m)) return true;
    bool menu = str_eq(m->path, MENU_PATH);
    if (m->kind != BUS_CALL || !tray.shown || (!menu && !str_eq(m->path, ITEM_PATH))) return false;
    if (str_eq(m->interface, PROPERTIES_INTERFACE)) return properties_call(bus, m, menu);
    if (str_eq(m->interface, "org.freedesktop.DBus.Introspectable")) {
        dbus_begin_reply(bus, m, "s");
        put_text(&bus->out, menu ? INTROSPECT_MENU : INTROSPECT_ITEM);
        dbus_send(bus);
        return true;
    }
    if (menu) return menu_call(bus, m);
    if (!item_call(m)) return false;
    dbus_begin_reply(bus, m, "");
    if (m->wants_reply) dbus_send(bus);
    return true;
}

// ---- showing and changing it

static void tell_panel(DBus *bus, const char *signal) {
    dbus_begin_signal(bus, ITEM_PATH, ITEM_INTERFACE, signal, "");
    dbus_send(bus);
}

static bool claim_name(DBus *bus) {
    enum { DO_NOT_QUEUE = 4 };
    dbus_begin_call(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "RequestName", "su");
    put_own_name(&bus->out);
    put_u32(&bus->out, DO_NOT_QUEUE);
    if (!dbus_send(bus)) return false;
    dbus_watch_owner(bus, WATCHER);
    return true;
}

// Half the size, each pixel the average of four; panels pick whichever is nearer to what they need.
static u32 *halve(Arena *a, const u32 *from, int size) {
    int half = size / 2;
    u32 *to = NEW_ARRAY(a, u32, half * half);
    for (int i = 0; i < half * half; i++) {
        const u32 *p = from + (i / half * size + i % half) * 2,
                  four[] = {p[0], p[1], p[size], p[size + 1]};
        u32 alpha = 0, sums[3] = {0};
        for (int k = 0; k < 4; k++) {
            u32 weight = four[k] >> 24;
            alpha += weight;
            for (int c = 0; c < 3; c++)
                sums[c] += (four[k] >> (8 * c) & 0xFF) * weight;
        }
        for (int c = 0; alpha && c < 3; c++)
            to[i] |= sums[c] / alpha << (8 * c);
        to[i] |= alpha / 4 << 24;
    }
    return to;
}

static bool same_items(const TrayItem *a, const TrayItem *b, size_t count) {
    for (size_t i = 0; i < count; i++) {
        bool same = a[i].id == b[i].id && a[i].checked == b[i].checked
                    && a[i].separator == b[i].separator && a[i].disabled == b[i].disabled
                    && a[i].depth == b[i].depth && a[i].mark == b[i].mark
                    && str_eq(a[i].label, b[i].label);
        if (!same) return false;
    }
    return true;
}

static bool same_text(TrayText a, TrayText b) {
    return str_eq(a.title, b.title) && str_eq(a.heading, b.heading) && str_eq(a.text, b.text);
}

static void remember(const u32 *argb, int size, TrayText text, const TrayItem *items,
                     size_t count) {
    Arena a = {0};
    size_t pixels = (size_t)size * (size_t)size;
    tray.icons[0] = (Icon){NEW_ARRAY(&a, u32, pixels), size};
    memcpy(tray.icons[0].pixels, argb, pixels * 4);
    tray.icons[1] = size >= 32 ? (Icon){halve(&a, argb, size), size / 2} : (Icon){0};
    tray.text = (TrayText){str_dup(&a, text.title), str_dup(&a, text.heading),
                           str_dup(&a, text.text)};
    tray.items = NEW_ARRAY(&a, TrayItem, count);
    tray.count = count;
    for (size_t i = 0; i < count; i++) {
        tray.items[i] = items[i];
        tray.items[i].label = str_dup(&a, items[i].label ? items[i].label : "");
    }
    arena_release(&tray.arena);
    tray.arena = a;
}

bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count) {
    DBus *bus = session_bus();
    if (!bus) return false;
    bool first = !tray.shown;
    bool new_icon = first || size != tray.icons[0].size
                    || memcmp(argb, tray.icons[0].pixels, (size_t)size * (size_t)size * 4);
    bool new_text = first || !same_text(text, tray.text);
    bool new_menu = first || count != tray.count || !same_items(items, tray.items, count);
    if (!new_icon && !new_text && !new_menu) return true;
    remember(argb, size, text, items, count);
    tray.shown = true;
    if (new_menu) tray.revision++;
    if (first) {
        if (!claim_name(bus)) return tray.shown = false;
        register_item(bus);
        return true;
    }
    if (new_icon) tell_panel(bus, "NewIcon");
    if (new_text) {
        tell_panel(bus, "NewTitle");
        tell_panel(bus, "NewToolTip");
    }
    if (new_menu) {
        dbus_begin_signal(bus, MENU_PATH, MENU_INTERFACE, "LayoutUpdated", "ui");
        put_u32(&bus->out, tray.revision);
        put_u32(&bus->out, 0);
        dbus_send(bus);
    }
    return true;
}

void tray_hide(void) {
    DBus *bus = session_bus();
    if (tray.shown && bus) { // giving up the name is how the panel learns that we left
        dbus_begin_call(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                        "org.freedesktop.DBus", "ReleaseName", "s");
        put_own_name(&bus->out);
        dbus_send(bus);
    }
    tray.shown = false;
    tray.count = 0;
    tray.items = NULL;
    arena_release(&tray.arena);
}
