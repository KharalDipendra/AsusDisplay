// See shortcut_actions.h.
#include "shortcut_actions.h"
#include "change.h"
#include "monitor/codes.h"

static void set(Desk *d, MonitorHandle monitor, SettingId id, i32 value) {
    change_carry_out(d, monitor, (Edit){.id = id, .kind = EDIT_SET, .amount = value}, FIRST_TRY);
}

// The setting as it is at this moment, because the monitor's own buttons change it too. NULL when
// this monitor does not have it or does not answer.
static const Setting *look(Desk *d, MonitorHandle monitor, SettingId id, u16 *value) {
    Monitor *m = desk_monitor(d, monitor);
    const Setting *s = m ? monitor_supported(m, id) : NULL;
    Reading now;
    if (!s) return NULL;
    monitor_new_round(m);
    if (!monitor_read(m, s, &now, NULL)) return NULL;
    *value = now.value;
    return s;
}

// ---- the menu of the monitor

// False, with a message for the user, when that does not work.
static bool send_key(Desk *d, MonitorHandle monitor, MenuKey key) {
    Monitor *m = desk_monitor(d, monitor);
    if (!m) return false;
    Err err;
    bool ok = monitor_setting(m, SETTING_OSD_KEYS)
                  ? monitor_write_code(m, VCP_OSD_KEYS, (u16)key, NULL, &err)
                  : fail(&err, "this monitor has no on-screen menu remote");
    if (!ok) event_message(true, "OSD command failed: %s", err.msg);
    return ok;
}

static void tell_keys(bool on) {
    event_send((Event){.kind = EVENT_MENU_KEYS, .menu_keys.on = on});
}

static bool open_menu(ShortcutActions *s, Desk *d, MonitorHandle monitor) {
    if (!send_key(d, monitor, MENU_OPEN)) return false;
    s->menu_is_open_on = monitor;
    return true;
}

static void note_closed(ShortcutActions *s) {
    if (s->menu_is_open_on == NO_MONITOR) return;
    s->menu_is_open_on = NO_MONITOR;
    tell_keys(false);
}

void menu_press(ShortcutActions *s, Desk *d, MenuKey key) {
    bool is_open = s->menu_is_open_on != NO_MONITOR;
    send_key(d, is_open ? s->menu_is_open_on : d->shown, key);
    if (key == MENU_CLOSE) note_closed(s);
}

void menu_toggle(ShortcutActions *s, Desk *d) {
    if (s->menu_is_open_on != NO_MONITOR)
        menu_press(s, d, MENU_CLOSE);
    else
        open_menu(s, d, d->shown);
}

void menu_check_monitor(ShortcutActions *s, const Desk *d) {
    if (!desk_monitor(d, s->menu_is_open_on)) note_closed(s);
}

// Pressed for another monitor, the shortcut takes the menu there. Only this way of opening it needs
// the keys on the keyboard: they are taken from all other programs.
static void toggle_menu_by_keyboard(ShortcutActions *s, Desk *d, MonitorHandle monitor) {
    MonitorHandle open_on = s->menu_is_open_on;
    if (open_on != NO_MONITOR) menu_press(s, d, MENU_CLOSE);
    if (open_on != monitor && open_menu(s, d, monitor)) tell_keys(true);
}

// ---- choices

enum { MOST_CHOICES = 128 };

// The choices that this monitor has. Returns how many.
static size_t choices_of(Monitor *m, const Setting *s, const Choice *out[MOST_CHOICES]) {
    u64 offered[2];
    size_t count = 0;
    monitor_offered(m, s, offered);
    for (size_t i = 0; i < s->choice_count && i < MOST_CHOICES; i++)
        if (offered[i / 64] >> i % 64 & 1) out[count++] = &s->choices[i];
    return count;
}

typedef enum { STOP_AT_THE_ENDS, GO_ROUND } AtTheEnd;

static void next_choice(Desk *d, MonitorHandle monitor, SettingId id, int step, AtTheEnd end) {
    u16 value;
    const Setting *s = look(d, monitor, id, &value);
    if (!s) return;
    const Choice *choices[MOST_CHOICES];
    int count = (int)choices_of(desk_monitor(d, monitor), s, choices), at = 0;
    if (!count) return;
    for (int i = 0; i < count; i++)
        if (choices[i]->value == value) at = i;
    at += step;
    at = end == GO_ROUND ? (at + count) % count : CLAMP(at, 0, count - 1);
    set(d, monitor, id, choices[at]->value);
}

static void toggle_crosshair(Desk *d, MonitorHandle monitor) {
    u16 value;
    const Setting *s = look(d, monitor, SETTING_CROSSHAIR, &value);
    if (!s) return;
    u16 next = !value;
    const Choice *choices[MOST_CHOICES];
    size_t count = value ? 0 : choices_of(desk_monitor(d, monitor), s, choices);
    for (size_t i = count; i-- > 0;)
        if (choices[i]->value) next = choices[i]->value;
    set(d, monitor, SETTING_CROSSHAIR, next);
}

// ---- switching between two values

// Notes the layout that the monitor had last, as far as the program knows. Asks for nothing.
static void note_layout(ShortcutActions *s, const Desk *d, MonitorHandle monitor) {
    Monitor *m = desk_monitor(d, monitor);
    const Setting *layout = m ? monitor_supported(m, SETTING_PIP_LAYOUT) : NULL;
    u16 value;
    if (layout && monitor_known(m, layout, &value) && value) s->last_pip_layout = value;
}

static void toggle_pip(ShortcutActions *s, Desk *d, MonitorHandle monitor) {
    u16 value;
    note_layout(s, d, monitor);
    if (!look(d, monitor, SETTING_PIP_LAYOUT, &value)) return;
    if (value) s->last_pip_layout = value;
    set(d, monitor, SETTING_PIP_LAYOUT, value ? 0 : MAX(s->last_pip_layout, 1));
}

void shortcut_notice_edit(ShortcutActions *s, Desk *d, MonitorHandle monitor, Edit edit) {
    if (edit.id != SETTING_PIP_LAYOUT) return;
    note_layout(s, d, monitor);
    if (edit.kind == EDIT_SET && edit.amount) s->last_pip_layout = (u16)edit.amount;
}

// To `second` when it is at `first`, otherwise to `first`.
static void alternate(Desk *d, MonitorHandle monitor, SettingId id, u16 first, u16 second) {
    u16 value;
    if (look(d, monitor, id, &value)) set(d, monitor, id, value == first ? second : first);
}

static void toggle(Desk *d, MonitorHandle monitor, SettingId id) {
    u16 value;
    if (look(d, monitor, id, &value)) set(d, monitor, id, !value);
}

// ---- all of them

// Those that move a value up or down.
static const struct {
    SettingId id;
    i32 amount;
} STEPS[SHORTCUT_COUNT] = {
    [SHORTCUT_BRIGHTNESS_UP] = {SETTING_BRIGHTNESS, 5},
    [SHORTCUT_BRIGHTNESS_DOWN] = {SETTING_BRIGHTNESS, -5},
    [SHORTCUT_CONTRAST_UP] = {SETTING_CONTRAST, 5},
    [SHORTCUT_CONTRAST_DOWN] = {SETTING_CONTRAST, -5},
    [SHORTCUT_SATURATION_UP] = {SETTING_SATURATION, 5},
    [SHORTCUT_SATURATION_DOWN] = {SETTING_SATURATION, -5},
    [SHORTCUT_OVERDRIVE_UP] = {SETTING_OVERDRIVE, 1},
    [SHORTCUT_OVERDRIVE_DOWN] = {SETTING_OVERDRIVE, -1},
    [SHORTCUT_BLUE_LIGHT_UP] = {SETTING_BLUE_LIGHT, 1},
    [SHORTCUT_BLUE_LIGHT_DOWN] = {SETTING_BLUE_LIGHT, -1},
};

static void step(Desk *d, MonitorHandle monitor, SettingId id, i32 amount) {
    Monitor *m = desk_monitor(d, monitor);
    if (!m || !monitor_supported(m, id)) return;
    change_carry_out(d, monitor, (Edit){.id = id, .kind = EDIT_STEP, .amount = amount}, FIRST_TRY);
}

void shortcut_carry_out(ShortcutActions *s, Desk *d, ShortcutId id, MonitorHandle monitor) {
    switch (id) {
    case SHORTCUT_MENU_REMOTE: toggle_menu_by_keyboard(s, d, monitor); break;
    case SHORTCUT_CROSSHAIR: toggle_crosshair(d, monitor); break;
    case SHORTCUT_PIP: toggle_pip(s, d, monitor); break;
    case SHORTCUT_KVM: alternate(d, monitor, SETTING_KVM, KVM_SMART, KVM_USB_B); break;
    case SHORTCUT_KVM_USB: alternate(d, monitor, SETTING_KVM, KVM_USB_B, KVM_USB_C); break;
    case SHORTCUT_SHADOW_BOOST_UP:
        next_choice(d, monitor, SETTING_SHADOW_BOOST, 1, STOP_AT_THE_ENDS);
        break;
    case SHORTCUT_SHADOW_BOOST_DOWN:
        next_choice(d, monitor, SETTING_SHADOW_BOOST, -1, STOP_AT_THE_ENDS);
        break;
    case SHORTCUT_FPS_COUNTER: next_choice(d, monitor, SETTING_FPS_COUNTER, 1, GO_ROUND); break;
    case SHORTCUT_NEXT_INPUT: next_choice(d, monitor, SETTING_INPUT, 1, GO_ROUND); break;
    case SHORTCUT_ASCR: toggle(d, monitor, SETTING_ASCR); break;
    case SHORTCUT_POWER_SAVING: toggle(d, monitor, SETTING_POWER_SAVING); break;
    default:
        if (id < SHORTCUT_COUNT) step(d, monitor, STEPS[id].id, STEPS[id].amount);
        break;
    }
}
