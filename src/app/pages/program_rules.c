// The card for picture modes and profiles that go with a program.
#include "pages.h"
#include "app/monitor_rows.h"

// A menu gets too long to find anything in it.
enum { PROGRAMS_OFFERED_MAX = 80 };

// ---- the rules there are

static const char *mode_label(const RowChoices *modes, i32 mode) {
    if (mode < 0) return "";
    for (size_t i = 0; i < modes->count; i++)
        if (modes->at[i]->value == (u16)mode) return modes->at[i]->label;
    return "Unknown mode";
}

// "mpv [PG32UCDM] → Cinema"
static const char *rule_text(Ui *ui, const ProgramRule *r, const RowChoices *modes) {
    const char *target = r->profile ? ui_fmt(ui, "Profile %s", r->profile)
                                    : mode_label(modes, r->mode);
    const char *monitor = r->monitor ? ui_fmt(ui, " [%s]", r->monitor) : "";
    return ui_fmt(ui, "%s%s → %s", r->process, monitor, target);
}

static void rule_lines(Ui *ui, App *a, const RowChoices *modes, bool disabled) {
    const ProgramRules *rules = &a->program_rules.rules;
    LineAction action = LINE_LEFT_ALONE;
    size_t which = 0;
    for (size_t i = 0; i < rules->count; i++) {
        const ProgramRule *r = &rules->at[i];
        LineAction here = rule_line(
            ui, (RuleLine){"program", i, r->name, rule_text(ui, r, modes), r->enabled, disabled});
        if (here) action = here, which = i;
    }
    if (action == LINE_SWITCHED)
        program_rules_enable_rule(&a->program_rules, which, !rules->at[which].enabled);
    if (action == LINE_REMOVED) app_say(a, program_rules_remove(&a->program_rules, which));
}

// ---- what is true of all of them

static bool enable_row(Ui *ui, ProgramRulesView *v) {
    const char *active = v->active;
    bool on = v->rules.enabled;
    const char *about = active ? ui_fmt(ui, "Now using the mode for %s", active)
                               : "When an app below is running, the monitor switches to its mode "
                                 "or profile.";
    if (ui_switch_row(ui, "program-rules-on", "Switch picture mode for apps", hint(about), &on,
                      false))
        program_rules_enable(v, on);
    return on;
}

static void monitor_choice(Ui *ui, App *a, bool disabled) {
    static const MonitorOption FIRST[] = {{NULL, "Active monitor"}, {"all", "All monitors"}};
    const char *model = a->program_rules.rules.monitor;
    if (monitor_option_row(ui, &a->monitors, "program-rules-monitor",
                           (MonitorOptions){FIRST, COUNT(FIRST)}, &model, disabled))
        program_rules_set_monitor(&a->program_rules, model);
}

static void default_mode_row(Ui *ui, ProgramRulesView *v, const RowChoices *modes, bool disabled) {
    if (!modes->count) return;
    Option options[CHOICES_MAX + 1] = {{KEEP_MODE, "Leave it"}};
    for (size_t i = 0; i < modes->count; i++)
        options[i + 1] = (Option){modes->at[i]->value, modes->at[i]->label};
    int mode = MAX(v->rules.default_mode, KEEP_MODE);
    if (ui_dropdown_row(ui, "program-rules-default", "When no matching app is open", NO_HINT,
                        (Options){options, modes->count + 1}, &mode, NULL, disabled))
        program_rules_set_default_mode(v, mode);
}

static void only_there_row(Ui *ui, ProgramRulesView *v, bool disabled) {
    bool on = v->rules.only_when_on_monitor;
    if (ui_switch_row(ui, "program-rules-only-there", "Only trigger on active monitor",
                      hint("Only switch when the app is in the foreground on that monitor."), &on,
                      disabled))
        program_rules_set_only_on_monitor(v, on);
}

// ---- a new one

static void program_picker(Ui *ui, const ProgramRulesView *v, TextField *process, bool disabled) {
    const InstalledApp *programs = v->programs;
    size_t count = MIN(v->program_count, PROGRAMS_OFFERED_MAX);
    if (!count) return;
    Option options[PROGRAMS_OFFERED_MAX];
    for (size_t i = 0; i < count; i++)
        options[i] = (Option){(int)i, ui_fmt(ui, "%s (%s)", programs[i].name, programs[i].process)};
    int chosen = -1;
    if (ui_dropdown_row(ui, "pick-program", "Pick installed app",
                        hint("Select an installed or running app to prefill the rule below."),
                        (Options){options, count}, &chosen, "Select app…", disabled))
        text_field_set(process, programs[chosen].process);
}

static void new_rule_line(Ui *ui, App *a, RuleDraft *draft, const RowChoices *modes,
                          bool disabled) {
    TargetMenu menu = target_menu(ui, modes->count + a->profiles.list.count);
    for (size_t i = 0; i < modes->count; i++)
        offer_target(&menu, (Target){.kind = TARGET_MODE, .value = modes->at[i]->value},
                     modes->at[i]->label);
    offer_profiles(ui, &menu, &a->profiles.list);
    ui_card_item(ui);
    ui_hbox_fill(ui, SPACE_2);
    bool add = ui_text_field(ui, "rule-process", &draft->process, "App name, e.g. cs2 or mpv",
                             false);
    target_dropdown(ui, "rule-target", &menu, &draft->target, disabled);
    add |= ui_button(ui, "rule-add", "Add", BUTTON_PRIMARY, disabled);
    ui_end(ui);
    ui_end(ui);
    if (!add) return;
    // Ready for the next one.
    ui_focus(ui, "rule-process");
    const Target *target = picked_target(ui, &draft->target);
    const Notice notice = program_rules_add(&a->program_rules, draft->process.text, target);
    if (notice.kind != NOTICE_ERROR) text_field_set(&draft->process, "");
    app_say(a, notice);
}

void program_rules_card(Ui *ui, App *a, RuleDraft *draft) {
    const Row *mode = monitors_row(&a->monitors, SETTING_MODE);
    if (!mode && !a->profiles.list.count) return;
    RowChoices modes = row_choices(mode);
    ui_card(ui, "Automatic Picture Mode");
    bool off = !enable_row(ui, &a->program_rules);
    ui_dim(ui, off);
    monitor_choice(ui, a, off);
    default_mode_row(ui, &a->program_rules, &modes, off);
    rule_lines(ui, a, &modes, off);
    only_there_row(ui, &a->program_rules, off);
    program_picker(ui, &a->program_rules, &draft->process, off);
    new_rule_line(ui, a, draft, &modes, off);
    ui_end(ui);
    ui_end(ui);
}
