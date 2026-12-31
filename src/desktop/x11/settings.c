// The desktop's scale, cursor theme and light or dark look, from the XSETTINGS manager and the X
// resource database. Where both say something, the first counts.
#include "base/number.h"
#include "base/str_list.h"
#include "base/text.h"
#include "../cursor_theme.h"
#include "x11.h"
#include <string.h>

static float scale_of_dpi(double dpi) {
    enum { USUAL = 96, LOWEST = 48, HIGHEST = 960 };
    return dpi >= LOWEST && dpi <= HIGHEST ? (float)(dpi / USUAL) : 1;
}

// The order of the coloured stripes in a pixel, such as "rgb" or "vbgr".
static bool has_stripes(const char *order) {
    return *order && !str_eq(order, "none") && !str_eq(order, "unknown");
}

// ---- X resources: lines of "Name:	value" in a property of the root window

static int whole_number(const char *text) {
    enum { LARGEST = 100000 };
    i64 v;
    return parse_number(text, &v) && v > 0 && v < LARGEST ? (int)v : 0;
}

static void use_resource(DesktopSettings *s, const char *name, const char *value) {
    double dpi;
    if (str_eq(name, "Xft.dpi") && parse_double(value, &dpi)) s->scale = scale_of_dpi(dpi);
    if (str_eq(name, "Xft.rgba")) s->subpixel = has_stripes(value);
    if (str_eq(name, "Xcursor.size")) s->cursor_size = whole_number(value);
    if (str_eq(name, "Xcursor.theme")) copy_text(s->cursor_theme, sizeof s->cursor_theme, value);
}

static void read_resources(DesktopSettings *s) {
    Arena a = {0};
    XProperty p = x_get_property(x11.screen.root, ATOM_RESOURCE_MANAGER, false);
    StrList lines = str_split(&a, p.data ? str_dupn(&a, (const char *)p.data, p.len) : "", '\n');
    for (size_t i = 0; i < lines.len; i++) {
        const char *line = lines.at[i], *colon = strchr(line, ':');
        if (!colon) continue;
        use_resource(s, str_dupn(&a, line, (size_t)(colon - line)), str_trim(&a, colon + 1));
    }
    arena_release(&a);
}

// ---- XSETTINGS: a program of the desktop holds them in a property of its window

static void use_integer(DesktopSettings *s, const char *name, i32 value) {
    enum { DPI_UNITS = 1024, LARGEST_CURSOR = 1024, LONGEST_DOUBLE_CLICK_MS = 2000 };
    if (value <= 0) return;
    if (str_eq(name, "Xft/DPI")) s->scale = scale_of_dpi((double)value / DPI_UNITS);
    if (str_eq(name, "Gtk/CursorThemeSize") && value < LARGEST_CURSOR) s->cursor_size = value;
    if (str_eq(name, "Net/DoubleClickTime"))
        s->double_click_ms = MIN(value, LONGEST_DOUBLE_CLICK_MS);
}

static void use_string(DesktopSettings *s, const char *name, const char *value) {
    if (str_eq(name, "Gtk/CursorThemeName") && *value)
        copy_text(s->cursor_theme, sizeof s->cursor_theme, value);
    if (str_eq(name, "Xft/RGBA")) s->subpixel = has_stripes(value);
    if (str_eq(name, "Net/ThemeName")) s->dark = str_endsi(value, "dark");
}

typedef struct {
    u8 byte_order, unused[3];
    u32 serial, n_settings;
} XsettingsHeader;
// Followed by the name, padded, then the serial number of the last change and the value: an
// integer, a string with its length in front, or a colour of 8 bytes.
typedef struct {
    u8 type, unused;
    u16 name_len;
} XsettingsEntry;
enum { TYPE_INTEGER, TYPE_STRING, TYPE_COLOR };

// Uses one setting and returns how long it is, 0 when something is wrong with it.
static size_t use_setting(DesktopSettings *s, const u8 *p, size_t len, Arena *a) {
    enum { SERIAL_SIZE = 4, COLOR_SIZE = 8 };
    XsettingsEntry entry;
    if (len < sizeof entry) return 0;
    memcpy(&entry, p, sizeof entry);
    size_t value = sizeof entry + padded(entry.name_len) + SERIAL_SIZE;
    if (value + 4 > len) return 0;
    const char *name = str_dupn(a, (const char *)p + sizeof entry, entry.name_len);
    u32 first = get32(p + value);
    switch (entry.type) {
    case TYPE_STRING:
        if (first > len - value - 4) return 0;
        use_string(s, name, str_dupn(a, (const char *)p + value + 4, first));
        return value + 4 + padded(first);
    case TYPE_COLOR: return value + COLOR_SIZE;
    case TYPE_INTEGER: use_integer(s, name, (i32)first); return value + 4;
    default: return value + 4;
    }
}

static void read_xsettings(DesktopSettings *s, const u8 *p, size_t len) {
    enum { LITTLE_ENDIAN_ORDER = 0 };
    XsettingsHeader header;
    if (len < sizeof header) return;
    memcpy(&header, p, sizeof header);
    if (header.byte_order != LITTLE_ENDIAN_ORDER) return;
    Arena a = {0};
    size_t at = sizeof header;
    for (u32 left = header.n_settings; left && at < len; left--) {
        size_t used = use_setting(s, p + at, len - at, &a);
        if (!used) break;
        at += used;
    }
    arena_release(&a);
}

// ---- both

static DesktopSettings read_settings(void) {
    DesktopSettings s = {.scale = 1, .double_click_ms = 400};
    read_resources(&s);
    if (x11.settings_window) {
        XProperty p = x_get_property(x11.settings_window, atom(A_XSETTINGS_SETTINGS), false);
        if (p.data) read_xsettings(&s, p.data, p.len);
    }
    choose_cursor_theme(&s);
    return s;
}

static void find_manager(void) {
    x11.settings_window = x_get_selection_owner(atom(A_XSETTINGS_SELECTION));
    if (x11.settings_window) x_select_input(x11.settings_window, WANT_PROPERTIES | WANT_STRUCTURE);
}

static void settings_changed(void) {
    DesktopSettings before = desktop.settings;
    bool was_dark = desktop_prefers_dark();
    desktop.settings = read_settings();
    const DesktopSettings *now = &desktop.settings;
    if (desktop_prefers_dark() != was_dark || now->subpixel != before.subpixel)
        push_event((DesktopEvent){.kind = EV_THEME});
    if (now->scale != before.scale || now->cursor_size != before.cursor_size
        || !str_eq(now->cursor_theme, before.cursor_theme))
        x11_window_settings_changed();
}

void x11_settings_start(void) {
    find_manager();
    desktop.settings = read_settings();
}

void x11_settings_event(const XEvent *e) {
    if (x11.purpose == X11_FOR_SHORTCUTS) return;
    if (x_event_type(e) == X_PROPERTY_NOTIFY) {
        u32 changed = e->property.atom;
        if (changed == ATOM_RESOURCE_MANAGER || changed == atom(A_XSETTINGS_SETTINGS))
            settings_changed();
    } else if (e->client_message.message_type == atom(A_MANAGER)
               && e->client_message.data.l[1] == atom(A_XSETTINGS_SELECTION)) {
        // The program that holds the settings has only started now, or again.
        find_manager();
        settings_changed();
    }
}
