// The tray icon. We publish a StatusNotifierItem on the session bus, with a com.canonical.dbusmenu
// for its menu, and register it with the "watcher". The panel reads both and calls us when the
// person does something with them.
#include "session.h"
#include "base/text.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define WATCHER_NAME "org.kde.StatusNotifierWatcher"
#define ITEM_INTERFACE "org.kde.StatusNotifierItem"

// ---- registering

// The bus name that belongs to the item.
static void put_item_name(BusWriter *w) {
    char name[64];
    snprintf(name, sizeof name, ITEM_INTERFACE "-%d-1", (int)getpid());
    put_text(w, name);
}

static bool claim_item_name(DBus *bus) {
    enum { DO_NOT_QUEUE = 4 };
    dbus_begin_call(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "RequestName", "su");
    put_item_name(&bus->out);
    put_u32(&bus->out, DO_NOT_QUEUE);
    return dbus_send(bus);
}

static void release_item_name(DBus *bus) {
    dbus_begin_call(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                    "ReleaseName", "s");
    put_item_name(&bus->out);
    dbus_send(bus);
}

// The answer says whether there is a tray. Without one it comes from the bus, as an error.
static void register_item(DBus *bus) {
    dbus_begin_call(bus, WATCHER_NAME, "/StatusNotifierWatcher", WATCHER_NAME,
                    "RegisterStatusNotifierItem", "s");
    put_item_name(&bus->out);
    buses.tray.question = dbus_send(bus);
}

void tray_answer(const DBusMessage *m) {
    Tray *t = &buses.tray;
    if (t->question && m->reply_to == t->question) t->registered = m->kind == BUS_RETURN;
}

// The panel may start after us or be restarted: we register again with whoever takes the name.
void tray_signal(const DBusMessage *m) {
    const char *watcher = dbus_new_owner(m, WATCHER_NAME);
    if (!watcher) return;
    buses.tray.registered = false;
    if (*watcher && buses.tray.shown) register_item(&buses.session);
}

bool tray_is_shown(void) {
    return session_bus() && buses.tray.registered;
}

// ---- what the panel calls

static bool item_call(const DBusMessage *m) {
    BusReader r = dbus_body(m);
    if (str_eq(m->member, "Activate")) {
        push_event((DesktopEvent){.kind = EV_TRAY_CLICK});
        return true;
    }
    if (str_eq(m->member, "Scroll")) {
        i32 delta = (i32)read_u32(&r);
        if (r.ok && delta)
            push_event((DesktopEvent){.kind = EV_TRAY_SCROLL, .tray_steps = delta > 0 ? 1 : -1});
        return true;
    }
    // Comes right before the click, and lets our window come to the front.
    if (str_eq(m->member, "ProvideXdgActivationToken")) {
        copy_text(desktop.activation_token, sizeof desktop.activation_token, read_text_value(&r));
        return true;
    }
    return str_eq(m->member, "SecondaryActivate") || str_eq(m->member, "ContextMenu");
}

bool tray_call(const DBusMessage *m) {
    DBus *bus = &buses.session;
    bool to_menu = str_eq(m->path, TRAY_MENU_PATH);
    if (!buses.tray.shown || (!to_menu && !str_eq(m->path, TRAY_ITEM_PATH))) return false;
    if (str_eq(m->interface, "org.freedesktop.DBus.Properties")) return tray_properties_call(m);
    if (str_eq(m->interface, "org.freedesktop.DBus.Introspectable")) return tray_introspect_call(m);
    if (to_menu) return tray_menu_call(m);
    if (!item_call(m)) return false;
    dbus_begin_reply(bus, m, "");
    if (m->wants_reply) dbus_send(bus);
    return true;
}

// ---- showing and changing it

static u32 average(const u32 four[4]) {
    u32 alpha = 0, sums[3] = {0}, result = 0;
    for (int i = 0; i < 4; i++) {
        u32 weight = four[i] >> 24;
        alpha += weight;
        for (int c = 0; c < 3; c++)
            sums[c] += (four[i] >> (8 * c) & 0xFF) * weight;
    }
    for (int c = 0; alpha && c < 3; c++)
        result |= sums[c] / alpha << (8 * c);
    return result | alpha / 4 << 24;
}

// Panels pick whichever size is nearer to what they need.
static TrayIcon half_as_large(Arena *a, const u32 *from, int size) {
    int half = size / 2;
    TrayIcon to = {.pixels = NEW_ARRAY(a, u32, half * half), .size = half};
    for (int y = 0; y < half; y++) {
        for (int x = 0; x < half; x++) {
            const u32 *p = from + (y * size + x) * 2;
            to.pixels[y * half + x] = average((const u32[]){p[0], p[1], p[size], p[size + 1]});
        }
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

static bool same_icon(const TrayIcon *a, const u32 *argb, int size) {
    size_t bytes = (size_t)size * (size_t)size * 4;
    return size == a->size && !memcmp(argb, a->pixels, bytes);
}

// Copies it all. What it is given may come from the last copy.
static void remember(const u32 *argb, int size, TrayText text, const TrayItem *items,
                     size_t count) {
    enum { WORTH_HALVING = 32 };
    Tray *t = &buses.tray;
    Arena a = {0};
    size_t pixels = (size_t)size * (size_t)size;
    t->icons[0] = (TrayIcon){.pixels = NEW_ARRAY(&a, u32, pixels), .size = size};
    memcpy(t->icons[0].pixels, argb, pixels * 4);
    t->icons[1] = size >= WORTH_HALVING ? half_as_large(&a, argb, size) : (TrayIcon){0};
    t->text = (TrayText){.title = str_dup(&a, text.title),
                         .heading = str_dup(&a, text.heading),
                         .text = str_dup(&a, text.text)};
    t->items = NEW_ARRAY(&a, TrayItem, count);
    t->count = count;
    for (size_t i = 0; i < count; i++) {
        t->items[i] = items[i];
        t->items[i].label = str_dup(&a, items[i].label ? items[i].label : "");
    }
    arena_release(&t->arena);
    t->arena = a;
}

static void item_changed(DBus *bus, const char *signal) {
    dbus_begin_signal(bus, TRAY_ITEM_PATH, ITEM_INTERFACE, signal, "");
    dbus_send(bus);
}

static bool show_first(DBus *bus) {
    if (!claim_item_name(bus)) return false;
    dbus_watch_owner(bus, WATCHER_NAME);
    register_item(bus);
    return true;
}

bool tray_show(const u32 *argb, int size, TrayText text, const TrayItem *items, size_t count) {
    Tray *t = &buses.tray;
    DBus *bus = session_bus();
    if (!bus) return false;
    bool new_icon = !t->shown || !same_icon(&t->icons[0], argb, size);
    bool new_text = !t->shown || !same_text(text, t->text);
    bool new_menu = !t->shown || count != t->count || !same_items(items, t->items, count);
    if (!new_icon && !new_text && !new_menu) return t->registered;
    remember(argb, size, text, items, count);
    if (new_menu) t->revision++;
    if (!t->shown) {
        t->shown = show_first(bus);
        return false;
    }
    if (new_icon) item_changed(bus, "NewIcon");
    if (new_text) {
        item_changed(bus, "NewTitle");
        item_changed(bus, "NewToolTip");
    }
    if (new_menu) tray_menu_changed();
    return t->registered;
}

void tray_hide(void) {
    Tray *t = &buses.tray;
    DBus *bus = session_bus();
    // That is how the panel learns that we left.
    if (t->shown && bus) release_item_name(bus);
    u32 revision = t->revision;
    arena_release(&t->arena);
    *t = (Tray){.revision = revision};
}
