// The desktop's scale, cursor theme and light or dark look, from the XSETTINGS manager and the X
// resource database.
#include "base/number.h"
#include "base/str_list.h"
#include "base/text.h"
#include "desktop/desktop_linux.h"
#include <stdlib.h>
#include <string.h>

void x_settings_watch(void) {
    X11 *x = &desktop.x;
    const u8 *r = x11_reply(
        x, x11_call(x, X_GET_SELECTION_OWNER, 0, desktop.atom[A_XSETTINGS_SELECTION]), NULL);
    desktop.settings_manager = r ? get32(r + 8) : 0;
    if (!desktop.settings_manager) return;
    x11_call(x, X_CHANGE_WINDOW, 0, desktop.settings_manager, X_ATTRIBUTE_EVENTS,
             X_WANT_PROPERTY | X_WANT_STRUCTURE);
}

static int whole_number(const char *text) {
    i64 v;
    return parse_number(text, &v) && v > 0 && v < 100000 ? (int)v : 0;
}
static float scale_of_dpi(double dpi) {
    return dpi >= 48 && dpi <= 960 ? (float)(dpi / 96) : 1;
}

static bool has_stripes(const char *order) {
    return *order && !str_eq(order, "none") && !str_eq(order, "unknown");
} // "rgb", "vbgr"

// Lines of "Name:	value" in a property of the root window.
static void read_resources(DesktopSettings *s) {
    Arena a = {0};
    X11Property p = x11_get_property(&desktop.x, desktop.x.root, ATOM_RESOURCE_MANAGER, false);
    StrList lines = str_split(&a, p.data ? str_dupn(&a, (const char *)p.data, p.len) : "", '\n');
    for (size_t i = 0; i < lines.len; i++) {
        const char *colon = strchr(lines.at[i], ':');
        if (!colon) continue;
        const char *name = str_dupn(&a, lines.at[i], (size_t)(colon - lines.at[i])),
                   *value = str_trim(&a, colon + 1);
        double dpi;
        if (str_eq(name, "Xft.dpi") && parse_double(value, &dpi)) s->scale = scale_of_dpi(dpi);
        if (str_eq(name, "Xft.rgba")) s->subpixel = has_stripes(value);
        if (str_eq(name, "Xcursor.size")) s->cursor_size = whole_number(value);
        if (str_eq(name, "Xcursor.theme"))
            copy_text(s->cursor_theme, sizeof s->cursor_theme, value);
    }
    arena_release(&a);
}

static void use_number(DesktopSettings *s, const char *name, i32 value) {
    if (str_eq(name, "Xft/DPI") && value > 0) s->scale = scale_of_dpi(value / 1024.0);
    if (str_eq(name, "Gtk/CursorThemeSize") && value > 0 && value < 1024) s->cursor_size = value;
    if (str_eq(name, "Net/DoubleClickTime") && value > 0) s->double_click_ms = MIN(value, 2000);
}
static void use_text(DesktopSettings *s, const char *name, const char *value) {
    if (str_eq(name, "Gtk/CursorThemeName") && *value)
        copy_text(s->cursor_theme, sizeof s->cursor_theme, value);
    if (str_eq(name, "Xft/RGBA")) s->subpixel = has_stripes(value);
    if (str_eq(name, "Net/ThemeName")) s->dark = str_endsi(value, "dark");
}

// The XSETTINGS format: a header, then a type, a name, a serial and a value for each entry, padded
// to 4 bytes.
static void read_xsettings(DesktopSettings *s, const u8 *p, size_t len) {
    enum { NUMBER, TEXT, COLOR };
    if (len < 12 || p[0] != 0) return; // 0: little-endian, like us
    Arena a = {0};
    size_t at = 12;
    for (u32 left = get32(p + 8); left && len - at >= 4; left--) {
        int type = p[at];
        size_t name_len = get16(p + at + 2), value = at + 4 + (name_len + 3) / 4 * 4 + 4;
        if (value + 4 > len) break;
        const char *name = str_dupn(&a, (const char *)p + at + 4, name_len);
        size_t size = type == TEXT ? get32(p + value) : 0;
        if (size > len - value - 4) break;
        if (type == NUMBER) use_number(s, name, (i32)get32(p + value));
        if (type == TEXT) use_text(s, name, str_dupn(&a, (const char *)p + value + 4, size));
        at = value + (type == COLOR ? 8 : 4 + (size + 3) / 4 * 4);
        if (at > len) break;
    }
    arena_release(&a);
}

DesktopSettings x_settings_read(void) {
    DesktopSettings s = {.scale = 1, .double_click_ms = 400};
    read_resources(&s);
    if (desktop.settings_manager) {
        X11Property p = x11_get_property(&desktop.x, desktop.settings_manager,
                                         desktop.atom[A_XSETTINGS_SETTINGS], false);
        if (p.data) read_xsettings(&s, p.data, p.len);
    }
    cursor_settings(&s);
    return s;
}
