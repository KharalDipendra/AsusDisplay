// The Picture page: what is changed most, then the rest of the picture, then HDR.
#include "setting_rows.h"
#include "pages.h"
#include "app/monitors_edit.h"

static const SettingId QUICK[] = {SETTING_MODE, SETTING_BRIGHTNESS, SETTING_CONTRAST};

static bool is_quick(const Row *r) {
    for (size_t i = 0; i < COUNT(QUICK); i++)
        if (r->state.setting->id == QUICK[i]) return true;
    return false;
}

static bool is_tuning(const Row *r) {
    return !is_quick(r) && setting_group(r->state.setting->id) != GROUP_HDR;
}

static void quick_card(Ui *ui, App *a, const RowList *list) {
    size_t count = 0;
    for (size_t i = 0; i < list->count; i++)
        count += is_quick(list->at[i]);
    if (!count) return;
    ui_card(ui, "Quick Picture");
    for (size_t i = 0; i < COUNT(QUICK); i++) {
        const Row *r = row_in(list, QUICK[i]);
        if (r) setting_row(ui, a, r);
    }
    ui_end(ui);
}

static void tuning_card(Ui *ui, App *a, const RowList *list) {
    size_t count = 0;
    for (size_t i = 0; i < list->count; i++)
        count += is_tuning(list->at[i]);
    if (!count) return;
    ui_card(ui, "Image Tuning");
    for (size_t i = 0; i < list->count; i++)
        if (is_tuning(list->at[i])) setting_row(ui, a, list->at[i]);
    ui_end(ui);
}

// ---- HDR

static void system_hdr_row(Ui *ui, MonitorHandle monitor, const OsDisplay *display) {
    bool on = display->hdr_enabled;
    const char *about = display->hdr_supported ? "Toggles Windows/KDE HDR output for this display."
                                               : "OS reports HDR unsupported on this output.";
    if (ui_switch_row(ui, "os-hdr", "OS HDR", hint(about), &on, !display->hdr_supported))
        computer_set_hdr(monitor, on);
}

static void hdr_mode_row(Ui *ui, App *a, const Row *r) {
    bool usable = row_is_usable(r);
    bool has_signal = usable && r->state.now.value != NO_HDR_SIGNAL;
    Hint about = usable && !has_signal
                     ? hint_warning("Enable OS HDR or send an HDR signal to select an HDR mode.")
                     : setting_hint(ui, a, r);
    RowChoices choices = row_choices(r);
    Option options[CHOICES_MAX];
    for (size_t i = 0; i < choices.count; i++)
        options[i] = (Option){choices.at[i]->value, choices.at[i]->label};
    const Choice *chosen = row_chosen(r);
    int value = chosen ? chosen->value : -1;
    setting_row_open(ui, r, about);
    if (ui_dropdown(ui, "hdr", (Options){options, choices.count}, &value, "No HDR signal",
                    !has_signal || !choices.count))
        app_edit(a, SETTING_HDR, (u16)value);
    ui_end(ui);
}

static void hdr_card(Ui *ui, App *a, const RowList *list) {
    const OsDisplay *display = computer_display(&a->computer, &monitors_active(&a->monitors)->info);
    const Row *mode = row_in(list, SETTING_HDR), *preview = row_in(list, SETTING_HDR_PREVIEW);
    if (!display && !mode && !preview) return;
    ui_card(ui, "HDR");
    if (display) system_hdr_row(ui, a->monitors.active, display);
    if (mode) hdr_mode_row(ui, a, mode);
    if (preview) setting_row(ui, a, preview);
    ui_end(ui);
}

// ---- comparing, and monitors of the same model

static bool has_twin(const MonitorsView *v, const MonitorView *m) {
    size_t alike = 0;
    for (size_t i = 0; i < v->count; i++)
        alike += model_is(v->at[v->present[i]]->info.model.name, m->info.model.name);
    return alike > 1;
}

static void compare_card(Ui *ui, App *a) {
    const MonitorView *m = monitors_active(&a->monitors);
    bool comparing = m->is_comparing;
    Preferences new = a->preferences;
    ui_card(ui, "Compare & Sync");
    if (ui_button_row(
            ui, "compare-toggle", "Before / After Compare",
            hint(
                "Temporarily preview your saved baseline, or flip back to compare with your recent edits."),
            comparing ? "Restore Edited" : "Preview Saved",
            comparing ? BUTTON_PRIMARY : BUTTON_NORMAL, false))
        monitors_compare(&a->monitors, !comparing);
    if (has_twin(&a->monitors, m)
        && ui_switch_row(
            ui, "mode-sync", "Same-model Mode Sync",
            hint(
                "Replicates Picture/Color changes and Reset across connected monitors of the same model."),
            &new.mode_sync, false))
        app_set_preferences(a, &new);
    ui_end(ui);
}

void picture_page(Ui *ui, App *a) {
    RowList list = rows_on_page(monitors_active(&a->monitors), PAGE_PICTURE);
    quick_card(ui, a, &list);
    tuning_card(ui, a, &list);
    hdr_card(ui, a, &list);
    compare_card(ui, a);
}
