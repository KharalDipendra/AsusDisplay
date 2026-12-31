#include "rule_parts.h"
#include "base/text.h"

// ---- targets

const Target *picked_target(Ui *ui, const PickedTarget *picked) {
    if (picked->kind == PICKED_NOTHING) return NULL;
    Target *target = NEW(ui_arena(ui), Target);
    switch (picked->kind) {
    case PICKED_NOTHING: break;
    case PICKED_PROFILE:
        *target = (Target){.kind = TARGET_PROFILE, .profile = ui_fmt(ui, "%s", picked->profile)};
        break;
    case PICKED_BRIGHTNESS:
        *target = (Target){.kind = TARGET_BRIGHTNESS, .value = picked->value};
        break;
    case PICKED_MODE: *target = (Target){.kind = TARGET_MODE, .value = picked->value}; break;
    }
    return target;
}

static void pick_target(PickedTarget *picked, const Target *target) {
    *picked = (PickedTarget){.value = target->value};
    switch (target->kind) {
    case TARGET_PROFILE:
        picked->kind = PICKED_PROFILE;
        copy_text(picked->profile, sizeof picked->profile, target->profile);
        break;
    case TARGET_BRIGHTNESS: picked->kind = PICKED_BRIGHTNESS; break;
    case TARGET_MODE: picked->kind = PICKED_MODE; break;
    }
}

static bool is_same_target(const Target *a, const Target *b) {
    if (!a || a->kind != b->kind) return false;
    return a->kind == TARGET_PROFILE ? str_eq(a->profile, b->profile) : a->value == b->value;
}

TargetMenu target_menu(Ui *ui, size_t most) {
    Arena *arena = ui_arena(ui);
    return (TargetMenu){NEW_ARRAY(arena, Option, most), NEW_ARRAY(arena, Target, most), 0};
}

void offer_target(TargetMenu *menu, Target target, const char *label) {
    menu->options[menu->count] = (Option){(int)menu->count, label};
    menu->targets[menu->count++] = target;
}

void offer_profiles(Ui *ui, TargetMenu *menu, const Profiles *profiles) {
    for (size_t i = 0; i < profiles->count; i++) {
        const char *name = profiles->at[i].name;
        offer_target(menu, (Target){.kind = TARGET_PROFILE, .profile = name},
                     ui_fmt(ui, "Profile: %s", name));
    }
}

void target_dropdown(Ui *ui, const char *id, const TargetMenu *menu, PickedTarget *picked,
                     bool disabled) {
    const Target *now = picked_target(ui, picked);
    int place = -1;
    for (size_t i = 0; i < menu->count && place < 0; i++)
        if (is_same_target(now, &menu->targets[i])) place = (int)i;
    if (ui_dropdown(ui, id, (Options){menu->options, menu->count}, &place, "Select target…",
                    disabled))
        pick_target(picked, &menu->targets[place]);
}

// ---- lines

LineAction rule_line(Ui *ui, RuleLine line) {
    LineAction action = LINE_LEFT_ALONE;
    bool on = line.is_on;
    ui_push_index(ui, (int)line.place);
    ui_row(ui, line.label, hint(line.about));
    ui_hbox(ui, 10);
    if (ui_switch(ui, ui_fmt(ui, "%s-line-on", line.list), &on, line.disabled))
        action = LINE_SWITCHED;
    if (ui_button(ui, ui_fmt(ui, "%s-line-remove", line.list), "Remove", BUTTON_DANGER,
                  line.disabled))
        action = LINE_REMOVED;
    ui_end(ui);
    ui_end(ui);
    ui_pop_index(ui);
    return action;
}

// ---- monitors

typedef struct {
    Option *options;
    const char **models;
    size_t count;
} ModelMenu;

static void offer_model(ModelMenu *menu, const char *model, const char *label) {
    menu->options[menu->count] = (Option){(int)menu->count, label};
    menu->models[menu->count++] = model;
}

static bool has_model(const ModelMenu *menu, const char *model) {
    for (size_t i = 0; i < menu->count; i++)
        if (str_eqi(menu->models[i], model)) return true;
    return false;
}

bool monitor_option_row(Ui *ui, const MonitorsView *v, const char *id, MonitorOptions first,
                        const char **model, bool disabled) {
    if (v->count < 2) return false;
    size_t most = first.count + v->count;
    ModelMenu menu = {NEW_ARRAY(ui_arena(ui), Option, most),
                      NEW_ARRAY(ui_arena(ui), const char *, most), 0};
    for (size_t i = 0; i < first.count; i++)
        offer_model(&menu, first.at[i].model, first.at[i].label);
    for (size_t i = 0; i < v->count; i++) {
        const char *name = v->at[v->present[i]]->info.model.name;
        if (!has_model(&menu, name)) offer_model(&menu, name, name);
    }
    int place = -1;
    for (size_t i = 0; i < menu.count && place < 0; i++)
        if (str_eq(menu.models[i], *model)) place = (int)i;
    if (!ui_dropdown_row(ui, id, "Apply to", NO_HINT, (Options){menu.options, menu.count}, &place,
                         NULL, disabled))
        return false;
    *model = menu.models[place];
    return true;
}
