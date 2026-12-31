// What the cards for the schedule and for the rules of programs have in common: a target to pick, a
// line for each entry, and the monitors it all applies to.
#pragma once
#include "app/monitors_view.h"
#include "app/target.h"
#include "ui/ui.h"

// ---- what the next entry will do

// A copy of a Target, since the profile it names may go before the entry is added.
typedef struct {
    enum { PICKED_NOTHING, PICKED_PROFILE, PICKED_BRIGHTNESS, PICKED_MODE } kind;
    u16 value;
    char profile[1024];
} PickedTarget;
// For this frame. NULL when nothing is picked.
const Target *picked_target(Ui *ui, const PickedTarget *picked);

typedef struct {
    Option *options;
    Target *targets;
    size_t count;
} TargetMenu;
// With room for that many.
TargetMenu target_menu(Ui *ui, size_t most);
void offer_target(TargetMenu *menu, Target target, const char *label);
void offer_profiles(Ui *ui, TargetMenu *menu, const Profiles *profiles);
void target_dropdown(Ui *ui, const char *id, const TargetMenu *menu, PickedTarget *picked,
                     bool disabled);

// ---- what is there already

typedef struct {
    // Both lists are on one page, so the ids of their buttons begin with this name.
    const char *list;
    size_t place;
    const char *label, *about;
    bool is_on, disabled;
} RuleLine;
typedef enum { LINE_LEFT_ALONE, LINE_SWITCHED, LINE_REMOVED } LineAction;
// A row with a switch and "Remove".
LineAction rule_line(Ui *ui, RuleLine line);

// ---- the monitors it applies to

typedef struct {
    // NULL, a word that stands for several, or a model.
    const char *model;
    const char *label;
} MonitorOption;
typedef struct {
    const MonitorOption *at;
    size_t count;
} MonitorOptions;
// "Apply to": the given options first, and then each model that is there. Changes `*model` and
// returns true like a control. Nothing is shown while there is only one monitor.
bool monitor_option_row(Ui *ui, const MonitorsView *v, const char *id, MonitorOptions first,
                        const char **model, bool disabled);
