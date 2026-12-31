// The tray's menu, as com.canonical.dbusmenu: the panel asks for the whole tree, draws it, and
// tells us what was clicked.
//
// The panel knows an item by its id, and 0 is the menu itself. In here an item goes by its number:
// its place in our list plus one.
#include "session.h"
#include "base/text.h"

#define MENU_INTERFACE "com.canonical.dbusmenu"

// ---- the tree
// Our list is flat: the items inside another one follow it and are deeper.

static int depth_of(size_t number) {
    return number ? buses.tray.items[number - 1].depth : -1;
}

static bool has_children(size_t number) {
    return number < buses.tray.count && depth_of(number + 1) > depth_of(number);
}

static u32 id_of(size_t number) {
    return number ? (u32)buses.tray.items[number - 1].id : 0;
}

// The panel may ask about an item that is gone. Then the number is one too high.
static size_t number_of(u32 id) {
    size_t number = 0;
    while (number <= buses.tray.count && id_of(number) != id)
        number++;
    return number;
}

static void put_item_entries(BusWriter *w, const TrayItem *item) {
    Arena a = {0};
    if (item->separator)
        put_entry_text(w, "type", "separator");
    else
        // A single one would mark the next letter as a shortcut.
        put_entry_text(w, "label", str_replace(&a, item->label, "_", "__"));
    if (item->disabled) put_entry_u32(w, "enabled", "b", false);
    if (item->mark != MARK_NONE || item->checked) {
        put_entry_text(w, "toggle-type", item->mark == MARK_RADIO ? "radio" : "checkmark");
        put_entry_u32(w, "toggle-state", "i", item->checked);
    }
    arena_release(&a);
}

static void put_properties(BusWriter *w, size_t number) {
    BusArray entries = put_array(w, 8);
    if (has_children(number)) put_entry_text(w, "children-display", "submenu");
    if (number) put_item_entries(w, &buses.tray.items[number - 1]);
    put_array_end(w, entries);
}

// An item as (ia{sv}av): its id, properties and children. `levels` limits how deep to go;
// negative means all the way.
static void put_layout(BusWriter *w, size_t number, int levels) {
    size_t count = buses.tray.count;
    put_struct(w);
    put_u32(w, id_of(number));
    put_properties(w, number);
    BusArray children = put_array(w, 1);
    for (size_t i = number + 1; levels && i <= count && depth_of(i) > depth_of(number); i++) {
        bool is_grandchild = depth_of(i) > depth_of(number + 1);
        if (is_grandchild) continue;
        put_signature(w, "(ia{sv}av)");
        put_layout(w, i, levels - 1);
    }
    put_array_end(w, children);
}

// ---- what the panel asks

static bool get_layout(DBus *bus, const DBusMessage *m) {
    BusReader r = dbus_body(m);
    size_t number = number_of(read_u32(&r));
    int levels = (int)read_u32(&r);
    if (!r.ok || number > buses.tray.count) return false;
    dbus_begin_reply(bus, m, "u(ia{sv}av)");
    put_u32(&bus->out, buses.tray.revision);
    put_layout(&bus->out, number, levels);
    return true;
}

static void put_item_properties(BusWriter *w, size_t number) {
    if (number > buses.tray.count) return;
    put_struct(w);
    put_u32(w, id_of(number));
    put_properties(w, number);
}

// Of the items with these ids, or of all when there are none.
static bool get_group_properties(DBus *bus, const DBusMessage *m) {
    // A wrong question must not make a huge answer.
    enum { MOST = 4096 };
    BusReader r = dbus_body(m);
    BusReader ids = read_array(&r);
    dbus_begin_reply(bus, m, "a(ia{sv})");
    BusArray list = put_array(&bus->out, 8);
    int read = 0;
    for (; read < MOST && read_item(&ids); read++)
        put_item_properties(&bus->out, number_of(read_u32(&ids)));
    for (size_t i = 0; !read && i <= buses.tray.count; i++)
        put_item_properties(&bus->out, i);
    put_array_end(&bus->out, list);
    return true;
}

// Item, what happened, a value that depends on it, and the time.
static void take_event(BusReader *r) {
    size_t number = number_of(read_u32(r));
    const char *event = read_text_value(r);
    read_variant(r);
    read_u32(r);
    if (!r->ok || !number || number > buses.tray.count || !str_eq(event, "clicked")) return;
    const TrayItem *item = &buses.tray.items[number - 1];
    if (!item->disabled && !item->separator)
        push_event((DesktopEvent){.kind = EV_TRAY_MENU, .tray_item = item->id});
}

static bool take_events(DBus *bus, const DBusMessage *m) {
    BusReader r = dbus_body(m);
    BusReader events = read_array(&r);
    while (read_item(&events) && read_struct(&events))
        take_event(&events);
    // The ids that we didn't know: none.
    dbus_begin_reply(bus, m, "ai");
    put_array_end(&bus->out, put_array(&bus->out, 4));
    return true;
}

// Writes the answer. False for a call that we don't know.
static bool begin_answer(DBus *bus, const DBusMessage *m) {
    if (str_eq(m->member, "GetLayout")) return get_layout(bus, m);
    if (str_eq(m->member, "GetGroupProperties")) return get_group_properties(bus, m);
    if (str_eq(m->member, "EventGroup")) return take_events(bus, m);
    if (str_eq(m->member, "Event")) {
        BusReader r = dbus_body(m);
        take_event(&r);
        dbus_begin_reply(bus, m, "");
        return true;
    }
    // The panel asks whether it has to read the menu again before it shows it.
    if (str_eq(m->member, "AboutToShow")) {
        dbus_begin_reply(bus, m, "b");
        put_bool(&bus->out, false);
        return true;
    }
    if (str_eq(m->member, "AboutToShowGroup")) {
        dbus_begin_reply(bus, m, "aiai");
        put_array_end(&bus->out, put_array(&bus->out, 4));
        put_array_end(&bus->out, put_array(&bus->out, 4));
        return true;
    }
    return false;
}

bool tray_menu_call(const DBusMessage *m) {
    DBus *bus = &buses.session;
    if (!begin_answer(bus, m)) return false;
    if (m->wants_reply) dbus_send(bus);
    return true;
}

void tray_menu_changed(void) {
    enum { WHOLE_MENU = 0 };
    DBus *bus = &buses.session;
    dbus_begin_signal(bus, TRAY_MENU_PATH, MENU_INTERFACE, "LayoutUpdated", "ui");
    put_u32(&bus->out, buses.tray.revision);
    put_u32(&bus->out, WHOLE_MENU);
    dbus_send(bus);
}
