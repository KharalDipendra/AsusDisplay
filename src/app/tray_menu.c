#include "base/text.h"
#include "desktop/tray.h"
#include "desktop/window.h"
#include <string.h>

enum { ICON_SIZE = 64 };

typedef enum {
    DO_NOTHING,
    DO_TOGGLE_WINDOW,
    DO_SELECT_MONITOR,
    DO_SET,
    DO_STEP_BRIGHTNESS,
    DO_APPLY_PROFILE,
    DO_BAR_POWER,
    DO_BAR_BRIGHTNESS,
    DO_STANDBY,
    DO_RESCAN,
    DO_QUIT,
} Action;
// What an item of the menu does. The number of the item in the list is its id.
typedef struct {
    Action action;
    int number;
    const char *key, *text;
} MenuCommand;

static struct {
    Arena arena, icon_arena;
    TrayItem *items;
    MenuCommand *commands;
    size_t count, room;
    u64 shown; // hash of what the system shows now
    u32 *icon;
} menu;

// ---- brightness in percent

static u32 full(u16 max) {
    return max ? max : 100;
}
static int to_percent(u16 raw, u16 max) {
    return (int)MIN((raw * 100u + full(max) / 2) / full(max), 100u);
}
static int from_percent(int percent, u16 max) {
    return (int)(((u32)percent * full(max) + 50) / 100);
}
static int step_of(int percent, u16 max) {
    int size = MAX(from_percent(percent < 0 ? -percent : percent, max), 1);
    return percent < 0 ? -size : size;
}

// ---- building the menu

static TrayItem *add(u8 depth, const char *label, MenuCommand command) {
    if (menu.count == menu.room) {
        size_t room = MAX(menu.room * 2, 64);
        TrayItem *items = NEW_ARRAY(&menu.arena, TrayItem, room);
        MenuCommand *commands = NEW_ARRAY(&menu.arena, MenuCommand, room);
        if (menu.count) {
            memcpy(items, menu.items, menu.count * sizeof *items);
            memcpy(commands, menu.commands, menu.count * sizeof *commands);
        }
        menu.items = items;
        menu.commands = commands;
        menu.room = room;
    }
    menu.commands[menu.count] = command;
    menu.items[menu.count] = (TrayItem){.id = (int)menu.count + 1, .label = label, .depth = depth};
    return &menu.items[menu.count++];
}
static void add_line(u8 depth) {
    add(depth, "", (MenuCommand){0})->separator = true;
}
static void add_submenu(const char *label) {
    add(0, label, (MenuCommand){0});
}
static void add_marked(TrayMark mark, bool checked, const char *label, MenuCommand command) {
    TrayItem *item = add(1, label, command);
    item->mark = (u8)mark;
    item->checked = checked;
}

static void add_choices(const App *a, const char *label, const char *key) {
    const Choice *choices[MAX_CHOICES];
    const FeatureState *f = app_feature(a, key);
    size_t offered = f ? feature_choices(f, choices) : 0, count = 0, now = 0;
    bool is_hdr = str_eq(key, "hdr"); // monitors refuse to switch HDR off
    for (size_t i = 0; i < offered; i++)
        if (!is_hdr || choices[i]->raw) choices[count++] = choices[i];
    if (!count) return;
    for (size_t i = 0; i < count; i++)
        if (str_eq(choices[i]->name, f->selected)) now = i;
    add_submenu(label);
    for (size_t i = 0; i < count; i++)
        add_marked(MARK_RADIO, i == now, choices[i]->label,
                   (MenuCommand){DO_SET, 0, key, choices[i]->name});
}

static const AppMonitor *monitor_of(const App *a) {
    return a->active < a->monitor_count ? &a->monitors[a->active] : NULL;
}

static const char *monitor_title(const AppMonitor *m, const char *oled) {
    const char *name = str_fmt(&menu.arena, "ASUS %s%s", m->model, m->is_oled ? oled : "");
    return *m->connector ? str_fmt(&menu.arena, "%s (%s)", name, m->connector) : name;
}

// A locked setting reports a value that says nothing.
static bool is_known(const FeatureState *f) {
    return f && !feature_locked(f);
}

static const char *header(const App *a, const FeatureState *brightness) {
    const AppMonitor *m = monitor_of(a);
    if (!m) return "AsusDisplay — No monitor detected";
    const char *percent = is_known(brightness)
                              ? str_fmt(&menu.arena, "%d%%",
                                        to_percent(brightness->current, brightness->max))
                              : "--";
    return str_fmt(&menu.arena, "%s — Brightness: %s", monitor_title(m, " OLED"), percent);
}

static void add_monitors(const App *a) {
    if (a->monitor_count < 2) return;
    add_submenu("Select Monitor");
    for (size_t i = 0; i < a->monitor_count; i++) {
        const AppMonitor *m = &a->monitors[i];
        const char *label = *m->connector ? str_fmt(&menu.arena, "%s (%s)", m->model, m->connector)
                                          : m->model;
        add_marked(MARK_RADIO, i == a->active, label,
                   (MenuCommand){DO_SELECT_MONITOR, (int)i, NULL, NULL});
    }
}

static void add_brightness(const FeatureState *f) {
    int now = is_known(f) ? to_percent(f->current, f->max) : -1;
    u16 max = f ? f->max : 100;
    add_submenu("Brightness");
    for (int percent = 100; percent >= 0; percent -= 20) {
        const char *input = str_fmt(&menu.arena, "%d", from_percent(percent, max));
        add_marked(MARK_CHECK, percent == now, str_fmt(&menu.arena, "%d%%", percent),
                   (MenuCommand){DO_SET, 0, "brightness", input});
    }
    add_line(1);
    add(1, "+10%", (MenuCommand){DO_STEP_BRIGHTNESS, step_of(10, max), NULL, NULL});
    add(1, "-10%", (MenuCommand){DO_STEP_BRIGHTNESS, step_of(-10, max), NULL, NULL});
}

static void add_profiles(const App *a) {
    if (!a->profiles.count) return;
    add_submenu("Saved Profiles");
    for (size_t i = 0; i < a->profiles.count; i++) {
        const char *name = str_dup(&menu.arena, a->profiles.at[i].name);
        add(1, name, (MenuCommand){DO_APPLY_PROFILE, 0, NULL, name});
    }
}

static void add_lightbar(const App *a) {
    static const int levels[] = {100, 50, 10};
    if (!a->lightbar_loaded || !a->has_lightbar) return;
    bool on = a->lightbar.state.zones.front_on || a->lightbar.state.zones.rgb_on;
    add_submenu("Light Bar");
    add_marked(MARK_CHECK, on, "Light Bar Power", (MenuCommand){DO_BAR_POWER, !on, NULL, NULL});
    add_line(1);
    for (size_t i = 0; i < COUNT(levels); i++)
        add(1, str_fmt(&menu.arena, "%d%%", levels[i]),
            (MenuCommand){DO_BAR_BRIGHTNESS, levels[i], NULL, NULL});
}

static void build_menu(const App *a) {
    const FeatureState *brightness = app_feature(a, "brightness");
    arena_reset(&menu.arena);
    menu.items = NULL;
    menu.commands = NULL;
    menu.count = menu.room = 0;
    add(0, header(a, brightness), (MenuCommand){0})->disabled = true;
    add(0, "Open / Hide AsusDisplay", (MenuCommand){DO_TOGGLE_WINDOW, 0, NULL, NULL});
    add_line(0);
    add_monitors(a);
    add_brightness(brightness);
    add_choices(a, "Picture Mode", "mode");
    add_choices(a, "HDR Mode", "hdr");
    add_choices(a, "Input Source", "input");
    add_profiles(a);
    add_lightbar(a);
    add_line(0);
    if (a->monitor_count) add(0, "Screen Standby", (MenuCommand){DO_STANDBY, 0, NULL, NULL});
    add(0, "Rescan Monitors", (MenuCommand){DO_RESCAN, 0, NULL, NULL});
    add(0, "Quit AsusDisplay", (MenuCommand){DO_QUIT, 0, NULL, NULL});
}

static TrayText tray_text(const App *a) {
    Arena *t = &menu.arena;
    const AppMonitor *m = monitor_of(a);
    if (!m)
        return (TrayText){"AsusDisplay", "AsusDisplay",
                          a->window_visible ? "AsusDisplay (Window Open)"
                                            : "AsusDisplay (Background)"};
    const FeatureState *brightness = app_feature(a, "brightness"),
                       *contrast = app_feature(a, "contrast"), *mode = app_feature(a, "mode");
    const Choice *chosen = mode && mode->selected ? feature_choice_named(mode, mode->selected)
                                                  : NULL;
    const char *heading = str_fmt(t, "ASUS %s", m->model), *title = heading,
               *text = monitor_title(m, " [OLED]");
    if (is_known(brightness)) {
        int percent = to_percent(brightness->current, brightness->max);
        title = str_fmt(t, "%s — %d%%", heading, percent);
        text = str_fmt(t, "%s | Brightness: %d%%", text, percent);
    }
    if (is_known(contrast)) text = str_fmt(t, "%s | Contrast: %u%%", text, contrast->current);
    if (chosen) text = str_fmt(t, "%s | Mode: %s", text, chosen->label);
    return (TrayText){title, heading, text};
}

// ---- showing it

static u64 hash_text(u64 h, const char *text) {
    for (; *text; text++)
        h = (h ^ (u8)*text) * 0x100000001B3;
    return (h ^ 0xFF) * 0x100000001B3; // so that "ab" "c" is not "a" "bc"
}

static u64 hash_menu(TrayText text) {
    u64 h = hash_text(hash_text(0xCBF29CE484222325, text.title), text.text);
    for (size_t i = 0; i < menu.count; i++) {
        const TrayItem *item = &menu.items[i];
        const MenuCommand *c = &menu.commands[i];
        h = hash_text(h, item->label);
        h = (h ^ ((u64)c->number << 8 | (u64)item->depth << 1 | item->checked)) * 0x100000001B3;
        if (c->text) h = hash_text(h, c->text);
    }
    return h;
}

void tray_update(const App *a) {
    build_menu(a);
    TrayText text = tray_text(a);
    u64 h = hash_menu(text);
    if (h == menu.shown) return;
    if (!menu.icon) menu.icon = app_icon(&menu.icon_arena, ICON_SIZE);
    if (tray_show(menu.icon, ICON_SIZE, text, menu.items, menu.count)) menu.shown = h;
}

void tray_release(void) {
    tray_hide();
    arena_release(&menu.arena);
    arena_release(&menu.icon_arena);
    memset(&menu, 0, sizeof menu);
}

// ---- what was chosen

TrayAsk tray_menu_chosen(App *a, int id) {
    if (id < 1 || (size_t)id > menu.count) return TRAY_NOTHING;
    MenuCommand c = menu.commands[id - 1];
    switch (c.action) {
    case DO_NOTHING: break;
    case DO_TOGGLE_WINDOW: return TRAY_TOGGLE_WINDOW;
    case DO_SELECT_MONITOR: app_select_monitor(a, (size_t)c.number); break;
    case DO_SET: app_set_and_keep(a, c.key, c.text); break;
    case DO_STEP_BRIGHTNESS: app_step_brightness(a, c.number); break;
    case DO_APPLY_PROFILE: app_apply_profile(a, c.text, true); break;
    case DO_BAR_POWER: app_lightbar_power(a, c.number); break;
    case DO_BAR_BRIGHTNESS: app_lightbar_brightness(a, (u8)c.number); break;
    case DO_STANDBY: app_standby(a); break;
    case DO_RESCAN: app_rescan(a); break;
    case DO_QUIT: app_request_quit(a); break;
    }
    return TRAY_NOTHING;
}

void tray_scrolled(App *a, int direction) {
    const FeatureState *f = app_feature(a, "brightness");
    app_step_brightness(a, step_of(direction > 0 ? 5 : -5, f ? f->max : 100));
}
