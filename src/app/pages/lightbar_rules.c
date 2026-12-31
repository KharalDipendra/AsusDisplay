// The card for when the light bar changes its preset by itself, and when it goes off.
#include "pages.h"
#include "base/text.h"

// The one picked for the next rule, or else the first there is.
static const char *preset_for_next(const LightbarPresets *presets, const LightbarDraft *draft,
                                   const char *otherwise) {
    if (draft->preset[0]) return draft->preset;
    return presets->count ? presets->at[0].name : otherwise;
}

// ---- by program

static void preset_dropdown(Ui *ui, const LightbarPresets *presets, LightbarDraft *draft) {
    const char *next = preset_for_next(presets, draft, NULL);
    Option *options = NEW_ARRAY(ui_arena(ui), Option, presets->count + 1);
    int chosen = -1;
    for (size_t i = 0; i < presets->count; i++) {
        options[i] = (Option){(int)i, presets->at[i].name};
        if (chosen < 0 && str_eq(presets->at[i].name, next)) chosen = (int)i;
    }
    if (ui_dropdown(ui, "lb-app-preset", (Options){options, presets->count}, &chosen,
                    "Select preset…", false))
        copy_text(draft->preset, sizeof draft->preset, options[chosen].label);
}

static bool new_program_line(Ui *ui, const LightbarPresets *presets, LightbarDraft *draft) {
    ui_card_item(ui);
    ui_hbox_fill(ui, SPACE_2);
    bool add = ui_text_field(ui, "lb-rule-proc", &draft->process, "App name for Light Bar preset",
                             false);
    preset_dropdown(ui, presets, draft);
    add |= ui_button(ui, "lb-rule-add", "Add App Rule", BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_end(ui);
    // Ready for the next one.
    if (add) ui_focus(ui, "lb-rule-proc");
    return add;
}

static void program_lines(Ui *ui, LightbarView *v, LightbarDraft *draft) {
    const LightbarRules *rules = &v->rules;
    const LightbarPresets *presets = &v->bar->presets;
    size_t removed = rules->program_count;
    for (size_t i = 0; i < rules->program_count; i++) {
        const LightbarProgram *p = &rules->programs[i];
        ui_push_index(ui, (int)i);
        if (ui_button_row(ui, "lb-app-del", p->process, hint(ui_fmt(ui, "Preset: %s", p->preset)),
                          "Remove", BUTTON_DANGER, false))
            removed = i;
        ui_pop_index(ui);
    }
    if (new_program_line(ui, presets, draft)) {
        if (lightbar_add_program(v, draft->process.text, preset_for_next(presets, draft, "Gaming")))
            text_field_set(&draft->process, "");
    } else if (removed < rules->program_count) {
        lightbar_remove_program(v, removed);
    }
}

// ---- by time

static void slot_lines(Ui *ui, LightbarView *v, const LightbarDraft *draft) {
    const LightbarRules *rules = &v->rules;
    size_t removed = rules->slot_count;
    for (size_t i = 0; i < rules->slot_count; i++) {
        const LightbarSlot *s = &rules->slots[i];
        const char *hours = ui_fmt(ui, "%02u:%02u – %02u:%02u", s->start_hour, s->start_minute,
                                   s->end_hour, s->end_minute);
        ui_push_index(ui, (int)i);
        if (ui_button_row(ui, "lb-slot-del", hours, hint(ui_fmt(ui, "Preset: %s", s->preset)),
                          "Remove", BUTTON_DANGER, false))
            removed = i;
        ui_pop_index(ui);
    }
    const char *preset = preset_for_next(&v->bar->presets, draft, "Night");
    if (ui_button_row(ui, "lb-add-night", "Quick Night Schedule",
                      hint("Adds a 22:00 – 06:00 slot using the selected preset."),
                      ui_fmt(ui, "Add 22:00–06:00 (%s)", preset), BUTTON_PRIMARY, false))
        lightbar_add_night(v, preset);
    else if (removed < rules->slot_count)
        lightbar_remove_slot(v, removed);
}

// ---- the card

static void trigger_row(Ui *ui, LightbarView *v) {
    static const Option TRIGGERS[] = {
        {BAR_BY_HAND, "Manual"}, {BAR_BY_PROGRAM, "AppSync"}, {BAR_BY_TIME, "Schedule"}};
    int trigger = (int)v->rules.trigger;
    if (ui_segmented_row(
            ui, "lb-auto-mode", "Lighting automation",
            hint("Automatically switch Light Bar preset by active app or time of day."),
            OPTIONS(TRIGGERS), &trigger, false))
        lightbar_set_trigger(v, (LightbarTrigger)trigger);
}

static void off_row(Ui *ui, LightbarView *v) {
    static const Option OFFS[] = {{BAR_STAYS_ON, "Never"},
                                  {BAR_OFF_WITH_SCREEN, "Monitor Standby"}};
    // The file may ask for going off with the computer. There is no button for that.
    bool with_screen = v->rules.off == BAR_OFF_WITH_SCREEN;
    int off = with_screen ? BAR_OFF_WITH_SCREEN : BAR_STAYS_ON;
    if (ui_segmented_row(ui, "lb-auto-off", "Auto light-off",
                         hint("Turns off the light bar when the monitor enters standby."),
                         OPTIONS(OFFS), &off, false))
        lightbar_set_off(v, (LightbarOff)off);
}

void lightbar_rules_card(Ui *ui, LightbarView *v, LightbarDraft *draft) {
    LightbarTrigger trigger = v->rules.trigger;
    ui_card(ui, "Light Bar Automation");
    trigger_row(ui, v);
    off_row(ui, v);
    switch (trigger) {
    case BAR_BY_HAND: break;
    case BAR_BY_PROGRAM: program_lines(ui, v, draft); break;
    case BAR_BY_TIME: slot_lines(ui, v, draft); break;
    }
    ui_end(ui);
}
