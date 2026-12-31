#include "tray_menu.h"
#include "base/text.h"
#include "monitor_rows.h"
#include "monitors_edit.h"
#include <string.h>

enum { ICON_SIZE = 64 };

// ---- the id of an item says what it does
// From the highest bit: 0, 4 bits for the command, 4 for the monitor it is about, 23 for the rest.

typedef enum {
    // Nothing to choose. The rest is its place, because every item needs an id of its own.
    COMMAND_NONE,
    COMMAND_TOGGLE_WINDOW,
    COMMAND_STANDBY,
    COMMAND_FIND_MONITORS,
    COMMAND_LEAVE,
    // The rest is a handle.
    COMMAND_SHOW_MONITOR,
    // 7 bits for the setting and 16 for the value.
    COMMAND_SET,
    // Percent.
    COMMAND_BRIGHTNESS,
    COMMAND_BRIGHTER,
    COMMAND_DARKER,
    // Of its name.
    COMMAND_APPLY_PROFILE,
    COMMAND_LIGHTBAR_POWER,
    COMMAND_LIGHTBAR_BRIGHTNESS,
} Command;
enum { REST_BITS = 23, MONITOR_BITS = 4, VALUE_BITS = 16 };
_Static_assert(COMMAND_LIGHTBAR_BRIGHTNESS < 16, "4 bits");
_Static_assert(SETTING_COUNT <= 1 << (REST_BITS - VALUE_BITS), "7 bits");

static u32 low_bits(u32 value, int bits) {
    return value & ((1u << bits) - 1);
}

static int id_for(Command command, MonitorHandle monitor, u32 rest) {
    return (int)((u32)command << (MONITOR_BITS + REST_BITS)
                 | low_bits((u32)monitor, MONITOR_BITS) << REST_BITS | low_bits(rest, REST_BITS));
}

#define HASH_START 0xCBF29CE484222325ull
static u64 hash(u64 h, u64 part) {
    return (h ^ part) * 0x100000001B3;
}
static u64 hash_text(u64 h, const char *text) {
    for (; *text; text++)
        h = hash(h, (u8)*text);
    // So that "ab" "c" is not the same as "a" "bc".
    return hash(h, 0xFF);
}

static u32 profile_number(const Profile *p) {
    u64 h = hash_text(HASH_START, p->name);
    return low_bits((u32)(h ^ h >> 32), REST_BITS);
}

// ---- brightness in percent. The monitor's own steps may be others

static u32 all_steps(u16 max) {
    return max ? max : 100;
}
static int to_percent(u16 value, u16 max) {
    return (int)MIN((value * 100u + all_steps(max) / 2) / all_steps(max), 100u);
}
static u16 from_percent(u32 percent, u16 max) {
    return (u16)((percent * all_steps(max) + 50) / 100);
}

static u16 max_brightness(const App *a) {
    const Row *r = monitors_row(&a->monitors, SETTING_BRIGHTNESS);
    return r ? r->state.now.max : 100;
}

// ---- putting items into the menu

static void make_room(TrayMenu *menu) {
    size_t room = MAX(menu->room * 2, 64);
    TrayItem *items = NEW_ARRAY(&menu->arena, TrayItem, room);
    if (menu->count) memcpy(items, menu->items, menu->count * sizeof *items);
    menu->items = items;
    menu->room = room;
}

static TrayItem *add(TrayMenu *menu, u8 depth, const char *label, int id) {
    if (menu->count == menu->room) make_room(menu);
    TrayItem *item = &menu->items[menu->count++];
    *item = (TrayItem){.id = id, .label = label, .depth = depth};
    return item;
}

// Nothing happens when it is chosen.
static TrayItem *add_silent(TrayMenu *menu, u8 depth, const char *label) {
    return add(menu, depth, label, id_for(COMMAND_NONE, 0, (u32)menu->count + 1));
}
static void add_line(TrayMenu *menu, u8 depth) {
    add_silent(menu, depth, "")->separator = true;
}
static void add_submenu(TrayMenu *menu, const char *label) {
    add_silent(menu, 0, label);
}
static void add_marked(TrayMenu *menu, TrayMark mark, bool checked, const char *label, int id) {
    TrayItem *item = add(menu, 1, label, id);
    item->mark = (u8)mark;
    item->checked = checked;
}

// ---- its parts

// "ASUS PG32UCDM OLED (DP-1)"
static const char *monitor_title(TrayMenu *menu, const MonitorView *m, const char *oled) {
    const char *name = str_fmt(&menu->arena, "ASUS %s%s", m->info.model.name,
                               m->info.model.is_oled ? oled : "");
    return m->info.connector ? str_fmt(&menu->arena, "%s (%s)", name, m->info.connector) : name;
}

static const char *header(TrayMenu *menu, const App *a) {
    const MonitorView *m = monitors_active(&a->monitors);
    const Row *r = monitors_row(&a->monitors, SETTING_BRIGHTNESS);
    if (!m) return "AsusDisplay — No monitor detected";
    const char *percent = "--";
    if (row_is_usable(r))
        percent = str_fmt(&menu->arena, "%d%%", to_percent(r->state.now.value, r->state.now.max));
    return str_fmt(&menu->arena, "%s — Brightness: %s", monitor_title(menu, m, " OLED"), percent);
}

static void add_monitors(TrayMenu *menu, const MonitorsView *v) {
    if (v->count < 2) return;
    add_submenu(menu, "Select Monitor");
    for (size_t i = 0; i < v->count; i++) {
        const MonitorHandle handle = v->present[i];
        const MonitorInfo *info = &v->at[handle]->info;
        const char *label = info->connector ? str_fmt(&menu->arena, "%s (%s)", info->model.name,
                                                      info->connector)
                                            : str_dup(&menu->arena, info->model.name);
        add_marked(menu, MARK_RADIO, handle == v->active, label,
                   id_for(COMMAND_SHOW_MONITOR, 0, (u32)handle));
    }
}

static void add_brightness(TrayMenu *menu, const App *a) {
    const Row *r = monitors_row(&a->monitors, SETTING_BRIGHTNESS);
    const MonitorHandle active = a->monitors.active;
    const int now = row_is_usable(r) ? to_percent(r->state.now.value, r->state.now.max) : -1;
    add_submenu(menu, "Brightness");
    for (int percent = 100; percent >= 0; percent -= 20)
        add_marked(menu, MARK_CHECK, percent == now, str_fmt(&menu->arena, "%d%%", percent),
                   id_for(COMMAND_BRIGHTNESS, active, (u32)percent));
    add_line(menu, 1);
    add(menu, 1, "+10%", id_for(COMMAND_BRIGHTER, active, 10));
    add(menu, 1, "-10%", id_for(COMMAND_DARKER, active, 10));
}

static void add_choices(TrayMenu *menu, const App *a, const char *label, SettingId id) {
    const Row *r = monitors_row(&a->monitors, id);
    RowChoices choices = row_choices(r);
    if (!choices.count) return;
    const Choice *chosen = row_chosen(r);
    size_t now = choices.count; // none
    for (size_t i = 0; i < choices.count; i++)
        if (choices.at[i] == chosen) now = i;
    add_submenu(menu, label);
    for (size_t i = 0; i < choices.count; i++)
        add_marked(
            menu, MARK_RADIO, i == now, choices.at[i]->label,
            id_for(COMMAND_SET, a->monitors.active, (u32)id << VALUE_BITS | choices.at[i]->value));
}

static void add_profiles(TrayMenu *menu, const Profiles *profiles, MonitorHandle active) {
    if (!profiles->count) return;
    add_submenu(menu, "Saved Profiles");
    for (size_t i = 0; i < profiles->count; i++)
        add(menu, 1, str_dup(&menu->arena, profiles->at[i].name),
            id_for(COMMAND_APPLY_PROFILE, active, profile_number(&profiles->at[i])));
}

static void add_lightbar(TrayMenu *menu, const LightbarInfo *bar) {
    static const u8 PERCENTS[] = {100, 50, 10};
    if (!bar) return;
    bool on = bar->state.zones.front_on || bar->state.zones.rgb_on;
    add_submenu(menu, "Light Bar");
    add_marked(menu, MARK_CHECK, on, "Light Bar Power", id_for(COMMAND_LIGHTBAR_POWER, 0, !on));
    add_line(menu, 1);
    for (size_t i = 0; i < COUNT(PERCENTS); i++)
        add(menu, 1, str_fmt(&menu->arena, "%u%%", PERCENTS[i]),
            id_for(COMMAND_LIGHTBAR_BRIGHTNESS, 0, PERCENTS[i]));
}

static void fill(TrayMenu *menu, const App *a) {
    arena_reset(&menu->arena);
    menu->count = menu->room = 0;
    add_silent(menu, 0, header(menu, a))->disabled = true;
    add(menu, 0, "Open / Hide AsusDisplay", id_for(COMMAND_TOGGLE_WINDOW, 0, 0));
    add_line(menu, 0);
    add_monitors(menu, &a->monitors);
    add_brightness(menu, a);
    add_choices(menu, a, "Picture Mode", SETTING_MODE);
    add_choices(menu, a, "HDR Mode", SETTING_HDR);
    add_choices(menu, a, "Input Source", SETTING_INPUT);
    add_profiles(menu, &a->profiles.list, a->monitors.active);
    add_lightbar(menu, a->lightbar.bar);
    add_line(menu, 0);
    if (a->monitors.count)
        add(menu, 0, "Screen Standby", id_for(COMMAND_STANDBY, a->monitors.active, 0));
    add(menu, 0, "Rescan Monitors", id_for(COMMAND_FIND_MONITORS, 0, 0));
    add(menu, 0, "Quit AsusDisplay", id_for(COMMAND_LEAVE, 0, 0));
}

// ---- the text of the icon

static TrayText icon_text(TrayMenu *menu, const App *a) {
    Arena *t = &menu->arena;
    const MonitorsView *v = &a->monitors;
    const MonitorView *m = monitors_active(v);
    if (!m)
        return (TrayText){"AsusDisplay", "AsusDisplay",
                          a->window_is_open ? "AsusDisplay (Window Open)"
                                            : "AsusDisplay (Background)"};
    const Row *brightness = monitors_row(v, SETTING_BRIGHTNESS),
              *contrast = monitors_row(v, SETTING_CONTRAST), *mode = monitors_row(v, SETTING_MODE);
    const Choice *chosen = mode ? row_chosen(mode) : NULL;
    const char *heading = str_fmt(t, "ASUS %s", m->info.model.name), *title = heading,
               *text = monitor_title(menu, m, " [OLED]");
    if (row_is_usable(brightness)) {
        int percent = to_percent(brightness->state.now.value, brightness->state.now.max);
        title = str_fmt(t, "%s — %d%%", heading, percent);
        text = str_fmt(t, "%s | Brightness: %d%%", text, percent);
    }
    if (row_is_usable(contrast))
        text = str_fmt(t, "%s | Contrast: %u%%", text, contrast->state.now.value);
    if (chosen) text = str_fmt(t, "%s | Mode: %s", text, chosen->label);
    return (TrayText){title, heading, text};
}

// ---- showing it

// Of all that can be seen of it and of what it does.
static u64 hash_menu(const TrayMenu *menu, TrayText text) {
    u64 h = hash_text(hash_text(HASH_START, text.title), text.text);
    for (size_t i = 0; i < menu->count; i++) {
        const TrayItem *item = &menu->items[i];
        u64 looks = (u64)item->depth << 16 | (u64)item->mark << 8 | (u64)item->disabled << 2
                    | (u64)item->separator << 1 | item->checked;
        h = hash(hash(hash_text(h, item->label), looks), (u32)item->id);
    }
    return h;
}

void tray_menu_update(TrayMenu *menu, const App *a) {
    fill(menu, a);
    TrayText text = icon_text(menu, a);
    u64 looks = hash_menu(menu, text);
    if (looks == menu->shown) return;
    if (!menu->icon) menu->icon = app_icon(&menu->icon_arena, ICON_SIZE);
    if (tray_show(menu->icon, ICON_SIZE, text, menu->items, menu->count)) menu->shown = looks;
}

void tray_menu_release(TrayMenu *menu) {
    tray_hide();
    arena_release(&menu->arena);
    arena_release(&menu->icon_arena);
    *menu = (TrayMenu){0};
}

// ---- what a person did

static void apply_profile(const App *a, u32 number) {
    const Profiles *profiles = &a->profiles.list;
    for (size_t i = 0; i < profiles->count; i++)
        if (profile_number(&profiles->at[i]) == number) {
            profiles_apply(a->monitors.active, profiles->at[i].name, true);
            return;
        }
}

// At least one step, or nothing would happen on a monitor with few of them.
static void change_brightness(const App *a, u32 percent, bool brighter) {
    int steps = MAX(from_percent(percent, max_brightness(a)), 1);
    monitors_step_brightness(&a->monitors, brighter ? steps : -steps,
                             a->preferences.sync_brightness);
}

// What the menu offers for the active monitor.
static void change_monitor(App *a, Command command, u32 rest) {
    switch (command) {
    case COMMAND_SET:
        app_edit_and_keep(a, (SettingId)(rest >> VALUE_BITS), (u16)low_bits(rest, VALUE_BITS));
        break;
    case COMMAND_BRIGHTNESS:
        app_edit_and_keep(a, SETTING_BRIGHTNESS, from_percent(rest, max_brightness(a)));
        break;
    case COMMAND_BRIGHTER: change_brightness(a, rest, true); break;
    case COMMAND_DARKER: change_brightness(a, rest, false); break;
    case COMMAND_APPLY_PROFILE: apply_profile(a, rest); break;
    case COMMAND_STANDBY: monitors_standby(&a->monitors); break;
    default: break;
    }
}

bool tray_menu_chosen(App *a, int id) {
    const Command command = (Command)((u32)id >> (MONITOR_BITS + REST_BITS));
    const u32 monitor = low_bits((u32)id >> REST_BITS, MONITOR_BITS);
    const u32 rest = low_bits((u32)id, REST_BITS);
    switch (command) {
    case COMMAND_NONE: break;
    case COMMAND_TOGGLE_WINDOW: return true;
    case COMMAND_FIND_MONITORS: monitors_find_again(&a->monitors); break;
    case COMMAND_LEAVE: app_leave(a); break;
    case COMMAND_SHOW_MONITOR: app_show_monitor(a, (MonitorHandle)rest); break;
    case COMMAND_LIGHTBAR_POWER: lightbar_set_power(&a->lightbar, rest); break;
    case COMMAND_LIGHTBAR_BRIGHTNESS: lightbar_set_brightness(&a->lightbar, (u8)rest); break;
    case COMMAND_SET:
    case COMMAND_BRIGHTNESS:
    case COMMAND_BRIGHTER:
    case COMMAND_DARKER:
    case COMMAND_APPLY_PROFILE:
    case COMMAND_STANDBY:
        // Another one may be active by now, and the person did not mean that one.
        if (monitor == low_bits((u32)a->monitors.active, MONITOR_BITS))
            change_monitor(a, command, rest);
        break;
    }
    a->redraw = true;
    return false;
}

void tray_menu_scrolled(App *a, int direction) {
    change_brightness(a, 5, direction > 0);
}
