// The connection to the X server: signing on, the keyboard layout, and handing every event to the file that it concerns.
// Under Wayland this runs too, but only once the app wants a global shortcut.
#include "desktop_linux.h"

static const char *const ATOM_NAMES[ATOM_COUNT_OURS] = {
    [A_UTF8_STRING] = "UTF8_STRING",
    [A_WM_PROTOCOLS] = "WM_PROTOCOLS",
    [A_WM_DELETE_WINDOW] = "WM_DELETE_WINDOW",
    [A_WM_CHANGE_STATE] = "WM_CHANGE_STATE",
    [A_NET_WM_PING] = "_NET_WM_PING",
    [A_NET_WM_SYNC_REQUEST] = "_NET_WM_SYNC_REQUEST",
    [A_NET_WM_SYNC_REQUEST_COUNTER] = "_NET_WM_SYNC_REQUEST_COUNTER",
    [A_NET_WM_NAME] = "_NET_WM_NAME",
    [A_NET_WM_PID] = "_NET_WM_PID",
    [A_NET_WM_ICON] = "_NET_WM_ICON",
    [A_NET_WM_WINDOW_TYPE] = "_NET_WM_WINDOW_TYPE",
    [A_NET_WM_WINDOW_TYPE_NORMAL] = "_NET_WM_WINDOW_TYPE_NORMAL",
    [A_NET_WM_STATE] = "_NET_WM_STATE",
    [A_NET_WM_STATE_MAXIMIZED_VERT] = "_NET_WM_STATE_MAXIMIZED_VERT",
    [A_NET_WM_STATE_MAXIMIZED_HORZ] = "_NET_WM_STATE_MAXIMIZED_HORZ",
    [A_NET_WM_STATE_HIDDEN] = "_NET_WM_STATE_HIDDEN",
    [A_NET_WM_MOVERESIZE] = "_NET_WM_MOVERESIZE",
    [A_NET_ACTIVE_WINDOW] = "_NET_ACTIVE_WINDOW",
    [A_NET_STARTUP_ID] = "_NET_STARTUP_ID",
    [A_NET_STARTUP_INFO_BEGIN] = "_NET_STARTUP_INFO_BEGIN",
    [A_NET_STARTUP_INFO] = "_NET_STARTUP_INFO",
    [A_MOTIF_WM_HINTS] = "_MOTIF_WM_HINTS",
    [A_XSETTINGS_SELECTION] = "_XSETTINGS_S0",
    [A_XSETTINGS_SETTINGS] = "_XSETTINGS_SETTINGS",
    [A_MANAGER] = "MANAGER",
    [A_CLIPBOARD] = "CLIPBOARD",
    [A_TARGETS] = "TARGETS",
    [A_TIMESTAMP] = "TIMESTAMP",
    [A_INCR] = "INCR",
    [A_TEXT] = "TEXT",
    [A_TEXT_PLAIN] = "text/plain",
    [A_TEXT_PLAIN_UTF8] = "text/plain;charset=utf-8",
    [A_CLIP_DATA] = "ASUSDISPLAY_CLIPBOARD",
};

// ---------------------------------------------------------------- keyboard layout

enum { XKB_USE = 0, XKB_SELECT_EVENTS = 1, XKB_GET_MAP = 8, XKB_CLIENT_FLAGS = 21, XKB_CORE_KEYBOARD = 0x100 };

static bool start_keyboard(Err *err) {
    enum { NEW_KEYBOARD_AND_MAP = 3, DETECTABLE_REPEAT = 1 };
    X11 *x = &desktop.x;
    u8 major = desktop.xkb.major;
    const u8 *r = major ? x11_reply(x, x11_call(x, major, XKB_USE, x11_pair(1, 0)), NULL) : NULL;
    if (!r || !r[1]) return fail(err, "The X server has no XKEYBOARD extension");
    x11_call(x, major, XKB_CLIENT_FLAGS, XKB_CORE_KEYBOARD, DETECTABLE_REPEAT, DETECTABLE_REPEAT, 0, 0, 0);
    x11_call(x, major, XKB_SELECT_EVENTS, x11_pair(XKB_CORE_KEYBOARD, NEW_KEYBOARD_AND_MAP), x11_pair(0, NEW_KEYBOARD_AND_MAP),
             x11_pair(0xFF, 0xFF));
    return true;
}

static void load_keymap(void) {
    enum { TYPES_SYMBOLS_AND_MODIFIERS = 1 | 2 | 4 };
    X11 *x = &desktop.x;
    size_t len;
    u32 request = x11_call(x, desktop.xkb.major, XKB_GET_MAP, x11_pair(XKB_CORE_KEYBOARD, TYPES_SYMBOLS_AND_MODIFIERS), 0, 0, 0, 0, 0);
    const u8 *r = x11_reply(x, request, &len);
    if (r) keymap_read(&desktop.keymap, r, len);
}

static bool layout_changed;

// ---------------------------------------------------------------- events

static void settings_changed(void) {
    if (desktop.wayland) return;
    DesktopSettings before = desktop.settings;
    bool was_dark = desktop_prefers_dark();
    desktop.settings = x_settings_read();
    if (desktop_prefers_dark() != was_dark || desktop.settings.subpixel != before.subpixel) push_event((Event){.kind = EV_THEME});
    bool same = before.scale == desktop.settings.scale && before.cursor_size == desktop.settings.cursor_size &&
                str_eq(before.cursor_theme, desktop.settings.cursor_theme);
    if (!same) x_window_settings_changed();
}

static void x_event(const u8 *p, size_t len) {
    int type = p[0] & 0x7F;
    const u32 *atom = desktop.atom;
    if (type >= desktop.randr.event && type <= desktop.randr.event + 1 && desktop.randr.major) return push_event((Event){.kind = EV_DISPLAYS});
    if (type == desktop.xkb.event) {
        layout_changed = true;
        return;
    }
    switch (type) {
    case X_KEY_PRESS: case X_KEY_RELEASE:
        if (layout_changed) load_keymap();                            // a key pressed after the change must use the new layout
        desktop.time = get32(p + 4);
        if (!x_shortcut_event(p)) x_window_event(p, len);
        return;
    case X_BUTTON_PRESS:
        desktop.time = get32(p + 4);
        break;
    case X_SELECTION_CLEAR: case X_SELECTION_REQUEST: case X_SELECTION_NOTIFY:
        return x_clipboard_event(p);
    case X_PROPERTY_NOTIFY:
        x_clipboard_event(p);
        if (get32(p + 8) == ATOM_RESOURCE_MANAGER || get32(p + 8) == atom[A_XSETTINGS_SETTINGS]) return settings_changed();
        break;
    case X_CLIENT_MESSAGE:
        if (get32(p + 8) != atom[A_MANAGER] || get32(p + 16) != atom[A_XSETTINGS_SELECTION]) break;
        x_settings_watch();
        return settings_changed();
    default: break;
    }
    x_window_event(p, len);
}

bool x_handle_events(void) {
    size_t len;
    bool any = false;
    for (const u8 *p; (p = x11_next_event(&desktop.x, &len)); any = true) x_event(p, len);
    if (layout_changed) {
        layout_changed = false;
        load_keymap();
        x_shortcuts_grab_again();
    }
    return any;
}

// ---------------------------------------------------------------- start and stop

static void intern_atoms(X11 *x) {
    u32 request[ATOM_COUNT_OURS];
    for (int i = 0; i < ATOM_COUNT_OURS; i++) {                       // all questions first, so that this takes one round trip
        size_t len = strlen(ATOM_NAMES[i]);
        request[i] = x11_send(x, X_INTERN_ATOM, 0, X11_WORDS((u32)len), ATOM_NAMES[i], len);
    }
    for (int i = 0; i < ATOM_COUNT_OURS; i++) {
        const u8 *r = x11_reply(x, request[i], NULL);
        desktop.atom[i] = r ? get32(r + 8) : 0;
    }
}

static void watch_displays(X11 *x) {
    enum { SELECT_INPUT = 4, SCREEN_CRTC_AND_OUTPUT = 1 | 2 | 4 };
    if (desktop.randr.major) x11_call(x, desktop.randr.major, SELECT_INPUT, x->root, SCREEN_CRTC_AND_OUTPUT);
}

static void make_helper(X11 *x) {
    enum { INPUT_ONLY = 2, EVENT_MASK = 1 << 11, PROPERTY_CHANGE = 1 << 22, STRUCTURE_NOTIFY = 1 << 17 };
    desktop.helper = x11_new_id(x);
    x11_call(x, X_CREATE_WINDOW, 0, desktop.helper, x->root, 0, x11_pair(1, 1), x11_pair(0, INPUT_ONLY), 0, EVENT_MASK, PROPERTY_CHANGE);
    x11_call(x, X_CHANGE_WINDOW, 0, x->root, EVENT_MASK, PROPERTY_CHANGE | STRUCTURE_NOTIFY);
}

static bool connect_to_server(Err *err) {
    X11 *x = &desktop.x;
    if (!x11_open(x, err)) return false;
    x11_extension(x, "XKEYBOARD", &desktop.xkb);
    x11_extension(x, "XInputExtension", &desktop.xinput);
    x11_extension(x, "RANDR", &desktop.randr);
    x11_extension(x, "MIT-SHM", &desktop.shm);
    x11_extension(x, "SYNC", &desktop.sync);
    x11_extension(x, "RENDER", &desktop.render);
    if (!start_keyboard(err)) return false;
    intern_atoms(x);
    load_keymap();
    make_helper(x);
    if (desktop.wayland) return true;                                 // only the shortcuts are X's business then
    watch_displays(x);
    x_settings_watch();
    desktop.settings = x_settings_read();
    return true;
}

bool x_start(Err *err) {
    x_stop();                                                         // under Wayland the X server may have ended and come back
    if (connect_to_server(err)) return true;
    x_stop();
    return false;
}

void x_stop(void) {
    x_clipboard_stop();
    x11_close(&desktop.x);
    arena_release(&desktop.keymap.arena);
}

void ask_manager(AtomIndex message, u32 window, const u32 data[5]) {
    enum { SUBSTRUCTURE_NOTIFY_AND_REDIRECT = 1 << 19 | 1 << 20 };
    X11 *x = &desktop.x;
    x11_call(x, X_SEND_EVENT, 0, x->root, SUBSTRUCTURE_NOTIFY_AND_REDIRECT, X_CLIENT_MESSAGE | 32 << 8, window, desktop.atom[message],
             data[0], data[1], data[2], data[3], data[4]);
}
