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

// Options that stand for texts. What was chosen is kept as text, because the list is gone after the
// frame.
typedef struct {
    Option *options; // their values count from 0
    const char **texts;
    size_t count;
} Choices;

static Choices choices_for(Ui *ui, size_t most) {
    Arena *arena = ui_arena(ui);
    return (Choices){NEW_ARRAY(arena, Option, most), NEW_ARRAY(arena, const char *, most), 0};
}
static void offer(Choices *c, const char *text, const char *label) {
    c->options[c->count] = (Option){(int)c->count, label};
    c->texts[c->count++] = text;
}

static bool offered(const Choices *c, const char *text) {
    for (size_t i = 0; i < c->count; i++)
        if (str_eqi(c->texts[i], text)) return true;
    return false;
}

static Options all_of(const Choices *c) {
    return (Options){c->options, c->count};
}
static int place_of(const Choices *c, const char *text) {
    for (size_t i = 0; i < c->count; i++)
        if (str_eq(c->texts[i], text)) return (int)i;
    return -1;
}

static void offer_profiles(Ui *ui, Choices *o, const App *a) {
    for (size_t i = 0; i < a->profiles.count; i++) {
        const char *name = a->profiles.at[i].name;
        offer(o, ui_fmt(ui, "profile:%s", name), ui_fmt(ui, "Profile: %s", name));
    }
}

static void offer_modes(Ui *ui, Choices *c, const FeatureState *mode) {
    const Choice *choices[MAX_CHOICES];
    size_t count = mode ? feature_choices(mode, choices) : 0;
    for (size_t i = 0; i < count; i++)
        offer(c, ui_fmt(ui, "mode:%u", choices[i]->raw), choices[i]->label);
}

static Choices monitor_choices(Ui *ui, const App *a, bool with_active) {
    Choices o = choices_for(ui, a->monitor_count + 2);
    if (with_active) offer(&o, "active", "Active monitor");
    offer(&o, "all", "All monitors");
    for (size_t i = 0; i < a->monitor_count; i++)
        if (!offered(&o, a->monitors[i].model))
            offer(&o, a->monitors[i].model, a->monitors[i].model);
    return o;
}

static const char *or_null(const char *text) {
    return *text ? text : NULL;
}

// ---- saved profiles

static void save_profile(Ui *ui, App *a) {
    app_save_profile(a, form.profile.text);
    text_field_set(&form.profile, "");
    ui_focus(ui, "profile-name");
}

static void profiles_card(Ui *ui, App *a) {
    enum { NOTHING, APPLY, EXPORT, DELETE } what = NOTHING;
    const char *name = NULL;
    bool save = false;
    ui_card(ui, "Saved Profiles");
    ui_card_item(ui);
    ui_hbox_fill(ui, SPACE_2);
    save |= ui_text_field(ui, "profile-name", &form.profile, "Profile name, e.g. Night", false);
    save |= ui_button(ui, "save-profile", "Save current settings", BUTTON_PRIMARY,
                      !a->monitor_count);
    ui_end(ui);
    ui_end(ui);
    for (size_t i = 0; i < a->profiles.count; i++) {
        const Profile *p = &a->profiles.at[i];
        int pressed = NOTHING;
        ui_push_index(ui, (int)i);
        ui_row(ui, p->name, hint(ui_fmt(ui, "Saved from %s", p->model)));
        ui_hbox(ui, 6);
        if (ui_button(ui, "apply", "Apply", BUTTON_PRIMARY, !a->monitor_count)) pressed = APPLY;
        if (ui_button(ui, "export", "Export…", BUTTON_NORMAL, false)) pressed = EXPORT;
        if (ui_button(ui, "delete", "Delete", BUTTON_DANGER, false)) pressed = DELETE;
        ui_end(ui);
        ui_end(ui);
        ui_pop_index(ui);
        if (pressed) {
            what = pressed;
            name = ui_fmt(ui, "%s", p->name);
        }
    }
    ui_switch_row(ui, "export-dwc-fmt", "Export in DisplayWidget Center format",
                  hint("Exports JSON compatible with official ASUS DisplayWidget Center."),
                  &form.displaywidget, false);
    if (ui_button_row(ui, "import", "Import a profile",
                      hint("Load an AsusDisplay or official DisplayWidget Center .json export."),
                      "Import…", BUTTON_NORMAL, false))
        files_ask(FILES_IMPORT_PROFILE, NULL, NULL);
    ui_end(ui);

    if (save) save_profile(ui, a);
    if (what == APPLY) app_apply_profile(a, name, false);
    if (what == EXPORT)
        files_ask(form.displaywidget ? FILES_EXPORT_DISPLAYWIDGET : FILES_EXPORT_PROFILE, name,
                  ui_fmt(ui, "%s.json", profile_file_name(ui_arena(ui), name)));
    if (what == DELETE) app_delete_profile(a, name);
}

// ---- a line of either list: a switch and a button to remove it

typedef enum { LINE_LEFT_ALONE, LINE_SWITCHED, LINE_REMOVED } LineAction;

// Both lists are on one page, so `list` keeps the buttons of their first lines apart, and so on.
static LineAction line(Ui *ui, const char *list, const char *label, const char *about, bool on,
                       bool disabled) {
    LineAction action = LINE_LEFT_ALONE;
    ui_row(ui, label, hint(about));
    ui_hbox(ui, 10);
    if (ui_switch(ui, ui_fmt(ui, "%s-line-on", list), &on, disabled)) action = LINE_SWITCHED;
    if (ui_button(ui, ui_fmt(ui, "%s-line-remove", list), "Remove", BUTTON_DANGER, disabled))
        action = LINE_REMOVED;
    ui_end(ui);
    ui_end(ui);
    return action;
}

// Changes `chosen`, which is the text of a choice.
static void target_dropdown(Ui *ui, const char *id, const Choices *targets, char chosen[256],
                            bool disabled) {
    int place = place_of(targets, chosen);
    if (ui_dropdown(ui, id, all_of(targets), &place, "Select target…", disabled))
        copy_text(chosen, 256, targets->texts[place]);
}

// ---- schedule

static void small_label(Ui *ui, const char *text) {
    ui_text_line(ui, text, TYPE_NUM, WEIGHT_REGULAR, ui_colors(ui)->subtle);
}

static u8 number_dropdown(Ui *ui, const char *id, u8 now, u8 end, u8 step, const char *placeholder,
                          bool disabled) {
    Option numbers[60];
    int count = end / step, chosen = now;
    for (int i = 0; i < count; i++)
        numbers[i] = (Option){i * step, ui_fmt(ui, "%02d", i * step)};
    ui_dropdown_sized(ui, id, 76, (Options){numbers, (size_t)count}, &chosen, placeholder,
                      disabled);
    return (u8)chosen;
}

static void new_schedule_line(Ui *ui, App *a, bool off) {
    Choices targets = choices_for(ui, 11 + a->profiles.count);
    for (int percent = 100; percent >= 0; percent -= 10)
        offer(&targets, ui_fmt(ui, "bright:%d", percent), ui_fmt(ui, "Brightness %d%%", percent));
    offer_profiles(ui, &targets, a);
    ui_card_item(ui);
    ui_hbox_wrap(ui, SPACE_2);
    small_label(ui, "At");
    form.hour = number_dropdown(ui, "schedule-hour", form.hour, 24, 1, "HH", off);
    small_label(ui, ":");
    form.minute = number_dropdown(ui, "schedule-min", form.minute, 60, 5, "MM", off);
    small_label(ui, "set");
    target_dropdown(ui, "schedule-new-target", &targets, form.schedule_target, off);
    bool add = ui_button(ui, "schedule-add", "Add", BUTTON_PRIMARY, off);
    ui_end(ui);
    ui_end(ui);
    if (add) app_schedule_add(a, form.hour, form.minute, or_null(form.schedule_target));
}

static const char *schedule_entry_text(Ui *ui, const ScheduleEntry *e) {
    if (e->profile) return ui_fmt(ui, "Profile: %s", e->profile);
    return e->brightness >= 0 ? ui_fmt(ui, "Brightness %d%%", e->brightness) : e->name;
}

static void schedule_card(Ui *ui, App *a) {
    const Schedule *s = &a->schedule;
    bool on = s->enabled, off = !on;
    ui_card(ui, "Day / Night Schedule");
    bool toggle = ui_switch_row(
        ui, "schedule-on", "Run brightness & profile schedule",
        hint(a->schedule_active
                 ? ui_fmt(ui, "Active: %s", a->schedule_active)
                 : "Automatically change brightness or apply a profile at set times of day."),
        &on, false);
    ui_dim(ui, off);
    const char *monitor = NULL;
    if (a->monitor_count > 1) {
        Choices o = monitor_choices(ui, a, false);
        int chosen = place_of(&o, s->monitor ? s->monitor : "all");
        if (ui_dropdown_row(ui, "schedule-monitor", "Apply to", NO_HINT, all_of(&o), &chosen, NULL,
                            off))
            monitor = o.texts[chosen];
    }
    if (!s->count) {
        ui_card_item(ui);
        ui_text(ui,
                "No times set yet — pick a time below to brighten in the morning or dim at night.",
                TYPE_META, WEIGHT_REGULAR, ui_colors(ui)->subtle);
        ui_end(ui);
    }
    LineAction action = LINE_LEFT_ALONE;
    size_t which = 0;
    for (size_t i = 0; i < s->count; i++) {
        const ScheduleEntry *e = &s->entries[i];
        ui_push_index(ui, (int)i);
        LineAction here = line(ui, "schedule", ui_fmt(ui, "%02u:%02u", e->hour, e->minute),
                               schedule_entry_text(ui, e), e->enabled, off);
        ui_pop_index(ui);
        if (here) action = here, which = i;
    }
    bool entry_on = action && s->entries[which].enabled;
    new_schedule_line(ui, a, off);
    ui_end(ui);
    ui_end(ui);

    if (toggle) app_schedule_enable(a, on);
    if (monitor) app_schedule_monitor(a, monitor);
    if (action == LINE_SWITCHED) app_schedule_entry_enable(a, which, !entry_on);
    if (action == LINE_REMOVED) app_schedule_remove(a, which);
}

// ---- automatic picture mode

static const char *mode_text(const FeatureState *mode, i32 raw) {
    const Choice *choices[MAX_CHOICES];
    size_t count = mode ? feature_choices(mode, choices) : 0;
    if (raw < 0) return "";
    for (size_t i = 0; i < count; i++)
        if (choices[i]->raw == (u16)raw) return choices[i]->label;
    return "Unknown mode";
}

static void rule_monitor_row(Ui *ui, App *a, bool off) {
    Choices o = monitor_choices(ui, a, true);
    int chosen = place_of(&o, a->appsync.monitor ? a->appsync.monitor : "active");
    if (ui_dropdown_row(ui, "appsync-monitor", "Apply to", NO_HINT, all_of(&o), &chosen, NULL, off))
        app_appsync_monitor(a, o.texts[chosen]);
}

static void fallback_row(Ui *ui, App *a, const FeatureState *mode, bool off) {
    const Choice *choices[MAX_CHOICES];
    size_t count = mode ? feature_choices(mode, choices) : 0;
    if (!count) return;
    Option options[MAX_CHOICES + 1] = {{-1, "Leave it"}};
    for (size_t i = 0; i < count; i++)
        options[i + 1] = (Option){choices[i]->raw, choices[i]->label};
    int raw = MAX(a->appsync.default_mode, -1);
    if (ui_dropdown_row(ui, "appsync-fallback", "When no matching app is open", NO_HINT,
                        (Options){options, count + 1}, &raw, NULL, off))
        app_appsync_default_mode(a, raw);
}

static void rule_lines(Ui *ui, App *a, const FeatureState *mode, bool off) {
    const AppSync *s = &a->appsync;
    LineAction action = LINE_LEFT_ALONE;
    size_t which = 0;
    for (size_t i = 0; i < s->rule_count; i++) {
        const AppRule *r = &s->rules[i];
        const char *target = r->profile ? ui_fmt(ui, "Profile %s", r->profile)
                                        : mode_text(mode, r->mode);
        const char *monitor = r->monitor ? ui_fmt(ui, " [%s]", r->monitor) : "";
        ui_push_index(ui, (int)i);
        LineAction here = line(ui, "appsync", r->name,
                               ui_fmt(ui, "%s%s → %s", r->process, monitor, target), r->enabled,
                               off);
        ui_pop_index(ui);
        if (here) action = here, which = i;
    }
    if (action == LINE_SWITCHED) app_appsync_rule_enable(a, which, !s->rules[which].enabled);
    if (action == LINE_REMOVED) app_appsync_remove(a, which);
}

static void installed_app_row(Ui *ui, App *a, bool off) {
    size_t count = MIN(a->installed_app_count, MOST_APPS_OFFERED);
    if (!count) return;
    Choices o = choices_for(ui, count);
    for (size_t i = 0; i < count; i++) {
        const InstalledApp *app = &a->installed_apps[i];
        offer(&o, app->process, ui_fmt(ui, "%s (%s)", app->name, app->process));
    }
    int chosen = -1;
    if (ui_dropdown_row(ui, "appsync-pick-app", "Pick installed app",
                        hint("Select an installed or running app to prefill the rule below."),
                        all_of(&o), &chosen, "Select app…", off))
        text_field_set(&form.process, o.texts[chosen]);
}

static void new_rule_line(Ui *ui, App *a, const FeatureState *mode, bool off) {
    Choices targets = choices_for(ui, MAX_CHOICES + a->profiles.count);
    offer_modes(ui, &targets, mode);

    offer_profiles(ui, &targets, a);
    ui_card_item(ui);
    ui_hbox_fill(ui, SPACE_2);
    bool add = ui_text_field(ui, "rule-process", &form.process, "App name, e.g. cs2 or mpv", false);
    target_dropdown(ui, "appsync-new-mode", &targets, form.app_target, off);
    add |= ui_button(ui, "rule-add", "Add", BUTTON_PRIMARY, off);
    ui_end(ui);
    ui_end(ui);
    if (add) ui_focus(ui, "rule-process"); // ready for the next one
    if (add && app_appsync_add(a, form.process.text, or_null(form.app_target)))
        text_field_set(&form.process, "");
}

static void app_rules_card(Ui *ui, App *a) {
    const FeatureState *mode = app_feature(a, "mode");
    if (!mode && !a->profiles.count) return;
    bool on = a->appsync.enabled, off = !on;
    ui_card(ui, "Automatic Picture Mode");
    if (ui_switch_row(
            ui, "appsync-on", "Switch picture mode for apps",
            hint(
                a->appsync_match
                    ? ui_fmt(ui, "Now using the mode for %s", a->appsync_match)
                    : "When an app below is running, the monitor switches to its mode or profile."),
            &on, false))
        app_appsync_enable(a, on);
    ui_dim(ui, off);
    if (a->monitor_count > 1) rule_monitor_row(ui, a, off);
    fallback_row(ui, a, mode, off);
    rule_lines(ui, a, mode, off);
    bool only_there = a->appsync.only_when_on_monitor;
    if (ui_switch_row(ui, "appsync-on-mon", "Only trigger on active monitor",
                      hint("Only switch when the app is in the foreground on that monitor."),
                      &only_there, off))
        app_appsync_only_on_monitor(a, only_there);
    installed_app_row(ui, a, off);
    new_rule_line(ui, a, mode, off);
    ui_end(ui);
    ui_end(ui);
}

void profiles_page(Ui *ui, App *a) {
    profiles_card(ui, a);
    schedule_card(ui, a);
    app_rules_card(ui, a);
}
