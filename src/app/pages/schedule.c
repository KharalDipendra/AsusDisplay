// The card for brightness and profiles by time of day.
#include "pages.h"

static const char *entry_text(Ui *ui, const ScheduleEntry *e) {
    if (e->profile) return ui_fmt(ui, "Profile: %s", e->profile);
    return e->brightness >= 0 ? ui_fmt(ui, "Brightness %d%%", e->brightness) : e->name;
}

static void entry_lines(Ui *ui, App *a, bool disabled) {
    const Schedule *s = &a->schedule.plan;
    LineAction action = LINE_LEFT_ALONE;
    size_t which = 0;
    if (!s->count) {
        ui_card_item(ui);
        ui_text(ui,
                "No times set yet — pick a time below to brighten in the morning or dim at night.",
                TYPE_META, WEIGHT_REGULAR, ui_colors(ui)->subtle);
        ui_end(ui);
    }
    for (size_t i = 0; i < s->count; i++) {
        const ScheduleEntry *e = &s->at[i];
        LineAction here = rule_line(ui, (RuleLine){"schedule", i,
                                                   ui_fmt(ui, "%02u:%02u", e->hour, e->minute),
                                                   entry_text(ui, e), e->enabled, disabled});
        if (here) action = here, which = i;
    }
    if (action == LINE_SWITCHED) schedule_enable_entry(&a->schedule, which, !s->at[which].enabled);
    if (action == LINE_REMOVED) app_say(a, schedule_remove(&a->schedule, which));
}

// ---- the line for a new entry

static void small_label(Ui *ui, const char *text) {
    ui_text_line(ui, text, TYPE_NUM, WEIGHT_REGULAR, ui_colors(ui)->subtle);
}

typedef struct {
    u8 end, step;
    const char *placeholder;
} Numbers;

static void number_dropdown(Ui *ui, const char *id, Numbers n, u8 *number, bool disabled) {
    Option options[60];
    int count = n.end / n.step, chosen = *number;
    for (int i = 0; i < count; i++)
        options[i] = (Option){i * n.step, ui_fmt(ui, "%02d", i * n.step)};
    if (ui_dropdown_sized(ui, id, 76, (Options){options, (size_t)count}, &chosen, n.placeholder,
                          disabled))
        *number = (u8)chosen;
}

static void target_choice(Ui *ui, const Profiles *profiles, PickedTarget *picked, bool disabled) {
    TargetMenu menu = target_menu(ui, 11 + profiles->count);
    for (int percent = 100; percent >= 0; percent -= 10)
        offer_target(&menu, (Target){.kind = TARGET_BRIGHTNESS, .value = (u16)percent},
                     ui_fmt(ui, "Brightness %d%%", percent));
    offer_profiles(ui, &menu, profiles);
    target_dropdown(ui, "schedule-new-target", &menu, picked, disabled);
}

static void new_entry_line(Ui *ui, App *a, EntryDraft *draft, bool disabled) {
    ui_card_item(ui);
    ui_hbox_wrap(ui, SPACE_2);
    small_label(ui, "At");
    number_dropdown(ui, "schedule-hour", (Numbers){24, 1, "HH"}, &draft->hour, disabled);
    small_label(ui, ":");
    number_dropdown(ui, "schedule-min", (Numbers){60, 5, "MM"}, &draft->minute, disabled);
    small_label(ui, "set");
    target_choice(ui, &a->profiles.list, &draft->target, disabled);
    bool add = ui_button(ui, "schedule-add", "Add", BUTTON_PRIMARY, disabled);
    ui_end(ui);
    ui_end(ui);
    if (!add) return;
    const Target *target = picked_target(ui, &draft->target);
    app_say(a, schedule_add(&a->schedule, draft->hour, draft->minute, target));
}

// ---- the card

static bool enable_row(Ui *ui, ScheduleView *v) {
    const char *active = v->active;
    bool on = v->plan.enabled;
    const char *about = active
                            ? ui_fmt(ui, "Active: %s", active)
                            : "Automatically change brightness or apply a profile at set times of "
                              "day.";
    if (ui_switch_row(ui, "schedule-on", "Run brightness & profile schedule", hint(about), &on,
                      false))
        schedule_enable(v, on);
    return on;
}

static void monitor_choice(Ui *ui, App *a, bool disabled) {
    static const MonitorOption FIRST[] = {{NULL, "All monitors"}};
    const char *model = a->schedule.plan.monitor;
    if (monitor_option_row(ui, &a->monitors, "schedule-monitor",
                           (MonitorOptions){FIRST, COUNT(FIRST)}, &model, disabled))
        schedule_set_monitor(&a->schedule, model);
}

void schedule_card(Ui *ui, App *a, EntryDraft *draft) {
    ui_card(ui, "Day / Night Schedule");
    bool off = !enable_row(ui, &a->schedule);
    ui_dim(ui, off);
    monitor_choice(ui, a, off);
    entry_lines(ui, a, off);
    new_entry_line(ui, a, draft, off);
    ui_end(ui);
    ui_end(ui);
}
