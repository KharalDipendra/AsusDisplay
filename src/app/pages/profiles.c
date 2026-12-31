// Saved profiles, the day and night schedule, and the picture mode for each app.
#include "pages.h"
#include "base/number.h"
#include "base/text.h"

enum { MOST_APPS_OFFERED = 80 };

// What is typed and picked, but not added yet.
static struct {
    TextField profile, process;
    bool displaywidget; // file format to export
    u8 hour, minute;
    char schedule_target[256], app_target[256]; // "bright:40", "mode:5", "profile:Night"
} form = {.hour = 21, .schedule_target = "bright:40"};

// ---- lists of choices

typedef struct {
    Option *at;
    size_t count;
} Options;

static Options options_for(size_t most) {
    return (Options){NEW_ARRAY(ui_arena(), Option, most), 0};
}
static void offer(Options *o, const char *value, const char *label) {
    o->at[o->count++] = (Option){value, label};
}

static bool offered(const Options *o, const char *value) {
    for (size_t i = 0; i < o->count; i++)
        if (str_eqi(o->at[i].value, value)) return true;
    return false;
}

static void offer_profiles(Options *o, const App *a) {
    for (size_t i = 0; i < a->profiles.count; i++) {
        const char *name = a->profiles.at[i].name;
        offer(o, ui_fmt("profile:%s", name), ui_fmt("Profile: %s", name));
    }
}

static Options monitor_options(const App *a, bool with_active) {
    Options o = options_for(a->monitor_count + 2);
    if (with_active) offer(&o, "active", "Active monitor");
    offer(&o, "all", "All monitors");
    for (size_t i = 0; i < a->monitor_count; i++)
        if (!offered(&o, a->monitors[i].model))
            offer(&o, a->monitors[i].model, a->monitors[i].model);
    return o;
}

// The dropdown's answer, remembered as text because the list it came from is gone after this frame.
static void pick_into(char *chosen, size_t size, const Options *o, int pick) {
    if (pick >= 0) copy_text(chosen, size, o->at[pick].value);
}
static const char *or_null(const char *text) {
    return *text ? text : NULL;
}

// ---- saved profiles

static void save_profile(App *a) {
    app_save_profile(a, form.profile.text);
    text_field_set(&form.profile, "");
    ui_focus("profile-name");
}

static void profiles_card(App *a) {
    enum { NOTHING, APPLY, EXPORT, DELETE } what = NOTHING;
    const char *name = NULL;
    bool save = false;
    ui_card("Saved Profiles");
    ui_card_item();
    ui_hbox_fill(SPACE_2);
    save |= ui_text_field("profile-name", &form.profile, "Profile name, e.g. Night", false);
    save |= ui_button("save-profile", "Save current settings", BUTTON_PRIMARY, !a->monitor_count);
    ui_end();
    ui_end();
    for (size_t i = 0; i < a->profiles.count; i++) {
        const Profile *p = &a->profiles.at[i];
        int pressed = NOTHING;
        ui_push_index((int)i);
        ui_row(p->name, hint(ui_fmt("Saved from %s", p->model)));
        ui_hbox(6);
        if (ui_button("apply", "Apply", BUTTON_PRIMARY, !a->monitor_count)) pressed = APPLY;
        if (ui_button("export", "Export…", BUTTON_NORMAL, false)) pressed = EXPORT;
        if (ui_button("delete", "Delete", BUTTON_DANGER, false)) pressed = DELETE;
        ui_end();
        ui_end();
        ui_pop_index();
        if (pressed) {
            what = pressed;
            name = ui_fmt("%s", p->name);
        }
    }
    ui_flip_row("export-dwc-fmt", "Export in DisplayWidget Center format",
                hint("Exports JSON compatible with official ASUS DisplayWidget Center."),
                &form.displaywidget, false);
    if (ui_button_row("import", "Import a profile",
                      hint("Load an AsusDisplay or official DisplayWidget Center .json export."),
                      "Import…", BUTTON_NORMAL, false))
        files_ask(FILES_IMPORT_PROFILE, NULL, NULL);
    ui_end();

    if (save) save_profile(a);
    if (what == APPLY) app_apply_profile(a, name, false);
    if (what == EXPORT)
        files_ask(form.displaywidget ? FILES_EXPORT_DISPLAYWIDGET : FILES_EXPORT_PROFILE, name,
                  ui_fmt("%s.json", profile_file_name(ui_arena(), name)));
    if (what == DELETE) app_delete_profile(a, name);
}

// ---- a line of either list: a switch and a button to remove it

typedef enum { LINE_LEFT_ALONE, LINE_SWITCHED, LINE_REMOVED } LineAction;

// Both lists are on one page, so `list` keeps the buttons of their first lines apart, and so on.
static LineAction line(const char *list, const char *label, const char *about, bool on,
                       bool disabled) {
    LineAction action = LINE_LEFT_ALONE;
    ui_row(label, hint(about));
    ui_hbox(10);
    if (ui_switch(ui_fmt("%s-line-on", list), on, disabled)) action = LINE_SWITCHED;
    if (ui_button(ui_fmt("%s-line-remove", list), "Remove", BUTTON_DANGER, disabled))
        action = LINE_REMOVED;
    ui_end();
    ui_end();
    return action;
}

// ---- schedule

static void small_label(const char *text) {
    ui_text_line(text, TYPE_NUM, WEIGHT_REGULAR, palette->subtle);
}

static u8 number_dropdown(const char *id, u8 now, u8 end, u8 step, const char *placeholder,
                          bool disabled) {
    Options o = options_for((size_t)(end / step));
    for (u8 n = 0; n < end; n = (u8)(n + step))
        offer(&o, ui_fmt("%u", n), ui_fmt("%02u", n));
    int pick = ui_dropdown(id, o.at, o.count, ui_fmt("%u", now), disabled, 76, placeholder);
    return pick >= 0 ? (u8)(pick * step) : now;
}

static void new_schedule_line(App *a, bool off) {
    Options targets = options_for(11 + a->profiles.count);
    for (int percent = 100; percent >= 0; percent -= 10)
        offer(&targets, ui_fmt("bright:%d", percent), ui_fmt("Brightness %d%%", percent));
    offer_profiles(&targets, a);
    ui_card_item();
    ui_hbox_wrap(SPACE_2);
    small_label("At");
    form.hour = number_dropdown("schedule-hour", form.hour, 24, 1, "HH", off);
    small_label(":");
    form.minute = number_dropdown("schedule-min", form.minute, 60, 5, "MM", off);
    small_label("set");
    int pick = ui_dropdown("schedule-new-target", targets.at, targets.count,
                           or_null(form.schedule_target), off, DROPDOWN_WIDTH, "Select target…");
    pick_into(form.schedule_target, sizeof form.schedule_target, &targets, pick);
    bool add = ui_button("schedule-add", "Add", BUTTON_PRIMARY, off);
    ui_end();
    ui_end();
    if (add) app_schedule_add(a, form.hour, form.minute, or_null(form.schedule_target));
}

static const char *schedule_entry_text(const ScheduleEntry *e) {
    if (e->profile) return ui_fmt("Profile: %s", e->profile);
    return e->brightness >= 0 ? ui_fmt("Brightness %d%%", e->brightness) : e->name;
}

static void schedule_card(App *a) {
    const Schedule *s = &a->schedule;
    bool off = !s->enabled;
    ui_card("Day / Night Schedule");
    bool toggle = ui_switch_row(
        "schedule-on", "Run brightness & profile schedule",
        hint(a->schedule_active
                 ? ui_fmt("Active: %s", a->schedule_active)
                 : "Automatically change brightness or apply a profile at set times of day."),
        !off, false);
    ui_dim(off);
    const char *monitor = NULL;
    if (a->monitor_count > 1) {
        Options o = monitor_options(a, false);
        int pick = ui_dropdown_row("schedule-monitor", "Apply to", NO_HINT, o.at, o.count,
                                   s->monitor ? s->monitor : "all", off, NULL);
        if (pick >= 0) monitor = o.at[pick].value;
    }
    if (!s->count) {
        ui_card_item();
        ui_text("No times set yet — pick a time below to brighten in the morning or dim at night.",
                TYPE_META, WEIGHT_REGULAR, palette->subtle);
        ui_end();
    }
    LineAction action = LINE_LEFT_ALONE;
    size_t which = 0;
    for (size_t i = 0; i < s->count; i++) {
        const ScheduleEntry *e = &s->entries[i];
        ui_push_index((int)i);
        LineAction here = line("schedule", ui_fmt("%02u:%02u", e->hour, e->minute),
                               schedule_entry_text(e), e->enabled, off);
        ui_pop_index();
        if (here) action = here, which = i;
    }
    bool on = action && s->entries[which].enabled;
    new_schedule_line(a, off);
    ui_end();
    ui_end();

    if (toggle) app_schedule_enable(a, off);
    if (monitor) app_schedule_monitor(a, monitor);
    if (action == LINE_SWITCHED) app_schedule_entry_enable(a, which, !on);
    if (action == LINE_REMOVED) app_schedule_remove(a, which);
}

// ---- automatic picture mode

static Options mode_options(const FeatureState *mode, const char *prefix) {
    const Choice *choices[MAX_CHOICES];
    size_t count = mode ? feature_choices(mode, choices) : 0;
    Options o = options_for(count + 1);
    for (size_t i = 0; i < count; i++)
        offer(&o, ui_fmt("%s%u", prefix, choices[i]->raw), choices[i]->label);
    return o;
}

static const char *mode_text(const FeatureState *mode, i32 raw) {
    const Choice *choices[MAX_CHOICES];
    size_t count = mode ? feature_choices(mode, choices) : 0;
    if (raw < 0) return "";
    for (size_t i = 0; i < count; i++)
        if (choices[i]->raw == (u16)raw) return choices[i]->label;
    return "Unknown mode";
}

static void rule_monitor_row(App *a, bool off) {
    Options o = monitor_options(a, true);
    int pick = ui_dropdown_row("appsync-monitor", "Apply to", NO_HINT, o.at, o.count,
                               a->appsync.monitor ? a->appsync.monitor : "active", off, NULL);
    if (pick >= 0) app_appsync_monitor(a, o.at[pick].value);
}

static void fallback_row(App *a, const FeatureState *mode, bool off) {
    Options modes = mode_options(mode, ""), o = options_for(modes.count + 1);
    if (!modes.count) return;
    offer(&o, "none", "Leave it");
    for (size_t i = 0; i < modes.count; i++)
        o.at[o.count++] = modes.at[i];
    i32 now = a->appsync.default_mode;
    int pick = ui_dropdown_row("appsync-fallback", "When no matching app is open", NO_HINT, o.at,
                               o.count, now < 0 ? "none" : ui_fmt("%d", now), off, NULL);
    i64 raw;
    if (pick >= 0)
        app_appsync_default_mode(a, parse_number(o.at[pick].value, &raw) ? (i32)raw : -1);
}

static void rule_lines(App *a, const FeatureState *mode, bool off) {
    const AppSync *s = &a->appsync;
    LineAction action = LINE_LEFT_ALONE;
    size_t which = 0;
    for (size_t i = 0; i < s->rule_count; i++) {
        const AppRule *r = &s->rules[i];
        const char *target = r->profile ? ui_fmt("Profile %s", r->profile)
                                        : mode_text(mode, r->mode);
        const char *monitor = r->monitor ? ui_fmt(" [%s]", r->monitor) : "";
        ui_push_index((int)i);
        LineAction here = line("appsync", r->name, ui_fmt("%s%s → %s", r->process, monitor, target),
                               r->enabled, off);
        ui_pop_index();
        if (here) action = here, which = i;
    }
    if (action == LINE_SWITCHED) app_appsync_rule_enable(a, which, !s->rules[which].enabled);
    if (action == LINE_REMOVED) app_appsync_remove(a, which);
}

static void installed_app_row(App *a, bool off) {
    size_t count = MIN(a->installed_app_count, MOST_APPS_OFFERED);
    if (!count) return;
    Options o = options_for(count);
    for (size_t i = 0; i < count; i++) {
        const InstalledApp *app = &a->installed_apps[i];
        offer(&o, app->process, ui_fmt("%s (%s)", app->name, app->process));
    }
    int pick = ui_dropdown_row(
        "appsync-pick-app", "Pick installed app",
        hint("Select an installed or running app to prefill the rule below."), o.at, o.count, NULL,
        off, "Select app…");
    if (pick >= 0) text_field_set(&form.process, o.at[pick].value);
}

static void new_rule_line(App *a, const FeatureState *mode, bool off) {
    Options modes = mode_options(mode, "mode:"),
            targets = options_for(modes.count + a->profiles.count + 1);
    for (size_t i = 0; i < modes.count; i++)
        targets.at[targets.count++] = modes.at[i];
    offer_profiles(&targets, a);
    ui_card_item();
    ui_hbox_fill(SPACE_2);
    bool add = ui_text_field("rule-process", &form.process, "App name, e.g. cs2 or mpv", false);
    int pick = ui_dropdown("appsync-new-mode", targets.at, targets.count, or_null(form.app_target),
                           off, DROPDOWN_WIDTH, "Select target…");
    pick_into(form.app_target, sizeof form.app_target, &targets, pick);
    add |= ui_button("rule-add", "Add", BUTTON_PRIMARY, off);
    ui_end();
    ui_end();
    if (add) ui_focus("rule-process"); // ready for the next one
    if (add && app_appsync_add(a, form.process.text, or_null(form.app_target)))
        text_field_set(&form.process, "");
}

static void app_rules_card(App *a) {
    const FeatureState *mode = app_feature(a, "mode");
    if (!mode && !a->profiles.count) return;
    bool off = !a->appsync.enabled;
    ui_card("Automatic Picture Mode");
    if (ui_switch_row(
            "appsync-on", "Switch picture mode for apps",
            hint(
                a->appsync_match
                    ? ui_fmt("Now using the mode for %s", a->appsync_match)
                    : "When an app below is running, the monitor switches to its mode or profile."),
            !off, false))
        app_appsync_enable(a, off);
    ui_dim(off);
    if (a->monitor_count > 1) rule_monitor_row(a, off);
    fallback_row(a, mode, off);
    rule_lines(a, mode, off);
    if (ui_switch_row("appsync-on-mon", "Only trigger on active monitor",
                      hint("Only switch when the app is in the foreground on that monitor."),
                      a->appsync.only_when_on_monitor, off))
        app_appsync_only_on_monitor(a, !a->appsync.only_when_on_monitor);
    installed_app_row(a, off);
    new_rule_line(a, mode, off);
    ui_end();
    ui_end();
}

void profiles_page(App *a) {
    profiles_card(a);
    schedule_card(a);
    app_rules_card(a);
}
