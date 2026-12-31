// Signs on to the X server, and hands every event to the file that it concerns.
#include "x11.h"

static void intern_atoms(void) {
#define X11_ATOM_NAME(index, name) name,
    static const char *const NAMES[] = {X11_ATOMS(X11_ATOM_NAME)};
    x_intern_atoms(NAMES, X11_ATOM_COUNT, x11.atoms);
}

// ---- events

void x11_person_acted(u32 time) {
    x11.time = time;
}

static void key_event(const XEvent *e) {
    // A key pressed after the change must use the new layout.
    if (x11.layout_changed) x11_keyboard_load_map();
    x11_person_acted(e->input.time);
    if (!x11_shortcut_event(&e->input) && x11.window.id) x11_key_event(&e->input);
}

static bool is_displays_event(int type) {
    // ScreenChangeNotify and Notify.
    enum { RANDR_EVENTS = 2 };
    XExtension randr = x11.extensions.randr;
    return randr.major && type >= randr.first_event && type < randr.first_event + RANDR_EVENTS;
}

static void handle_event(const XEvent *e, size_t len) {
    int type = x_event_type(e);
    if (is_displays_event(type)) {
        push_event((DesktopEvent){.kind = EV_DISPLAYS});
        return;
    }
    if (type == x11.extensions.xkb.first_event) {
        x11.layout_changed = true;
        return;
    }
    switch (type) {
    case X_KEY_PRESS:
    case X_KEY_RELEASE: key_event(e); break;
    case X_BUTTON_PRESS: x11_person_acted(e->input.time); __attribute__((fallthrough));
    case X_BUTTON_RELEASE:
    case X_MOTION_NOTIFY:
    case X_ENTER_NOTIFY:
    case X_LEAVE_NOTIFY:
        if (x11.window.id) x11_pointer_event(e);
        break;
    case X_GENERIC_EVENT:
        if (x11.window.id) x11_xinput2_event(&e->generic, len);
        break;
    case X_SELECTION_CLEAR:
    case X_SELECTION_REQUEST:
    case X_SELECTION_NOTIFY: x11_clipboard_event(e); break;
    case X_PROPERTY_NOTIFY:
        x11_clipboard_event(e);
        x11_settings_event(e);
        x11_window_event(e);
        break;
    case X_CLIENT_MESSAGE:
        x11_settings_event(e);
        x11_window_event(e);
        break;
    default: x11_window_event(e); break;
    }
}

bool x11_handle_events(void) {
    size_t len;
    bool any = false;
    for (const XEvent *e; (e = x_next_event(&len)); any = true)
        handle_event(e, len);
    if (x11.layout_changed) {
        x11.layout_changed = false;
        x11_keyboard_load_map();
        x11_shortcuts_grab_again();
    }
    return any;
}

// ---- start and stop

static void find_extensions(void) {
    x11.extensions.xkb = x_query_extension("XKEYBOARD");
    x11.extensions.xinput = x_query_extension("XInputExtension");
    x11.extensions.randr = x_query_extension("RANDR");
    x11.extensions.shm = x_query_extension("MIT-SHM");
    x11.extensions.sync = x_query_extension("SYNC");
    x11.extensions.render = x_query_extension("RENDER");
}

// RANDR tells when a monitor is plugged in or removed.
static void watch_displays(void) {
    enum { RANDR_SELECT_INPUT = 4 };
    enum { SCREEN_CHANGE = 1 << 0, CRTC_CHANGE = 1 << 1, OUTPUT_CHANGE = 1 << 2 };
    if (!x11.extensions.randr.major) return;
    x_call(x11.extensions.randr.major, RANDR_SELECT_INPUT, x11.screen.root,
           SCREEN_CHANGE | CRTC_CHANGE | OUTPUT_CHANGE);
}

static bool sign_on(Err *err) {
    if (!x_open(err)) return false;
    find_extensions();
    if (!x11_keyboard_start(err)) return false;
    intern_atoms();
    x11_keyboard_load_map();
    x11.helper_window = x_create_input_only_window(x11.screen.root, WANT_PROPERTIES);
    x_select_input(x11.screen.root, WANT_PROPERTIES | WANT_STRUCTURE);
    x11_shortcuts_grab_again();
    if (x11.purpose == X11_FOR_SHORTCUTS) return true;
    watch_displays();
    x11_settings_start();
    return true;
}

// The list of shortcuts stays, for the server that may come back.
static void sign_off(void) {
    x_close();
    x11_clipboard_forget();
    x11_keyboard_stop();
    typeof(x11.shortcuts) shortcuts = x11.shortcuts;
    memset(&x11, 0, sizeof x11);
    x11.shortcuts = shortcuts;
}

bool x11_start(X11Purpose purpose, Err *err) {
    sign_off();
    x11.purpose = purpose;
    if (sign_on(err)) return true;
    sign_off();
    return false;
}

void x11_stop(void) {
    sign_off();
    x11.shortcuts.count = 0;
}

bool x11_gone(void) {
    return x11.connection.state != X_OPEN;
}

int x11_socket(void) {
    return x11.connection.state == X_OPEN ? x11.connection.fd : -1;
}

void x11_flush(void) {
    x_flush();
}
