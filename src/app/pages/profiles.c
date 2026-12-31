// The Profiles page: saved profiles, and below them what applies one by itself.
#include "pages.h"

static void name_line(Ui *ui, App *a, ProfileDraft *draft) {
    bool save = false;
    ui_card_item(ui);
    ui_hbox_fill(ui, SPACE_2);
    save |= ui_text_field(ui, "profile-name", &draft->name, "Profile name, e.g. Night", false);
    save |= ui_button(ui, "save-profile", "Save current settings", BUTTON_PRIMARY,
                      !a->monitors.count);
    ui_end(ui);
    ui_end(ui);
    if (!save) return;
    app_say(a, profiles_save_as(a->monitors.active, draft->name.text));
    text_field_set(&draft->name, "");
    ui_focus(ui, "profile-name");
}

typedef enum { PROFILE_LEFT_ALONE, PROFILE_APPLY, PROFILE_EXPORT, PROFILE_DELETE } ProfileAction;

static ProfileAction profile_row(Ui *ui, const Profile *p, bool can_apply) {
    ProfileAction action = PROFILE_LEFT_ALONE;
    ui_row(ui, p->name, hint(ui_fmt(ui, "Saved from %s", p->model ? p->model : "")));
    ui_hbox(ui, 6);
    if (ui_button(ui, "apply", "Apply", BUTTON_PRIMARY, !can_apply)) action = PROFILE_APPLY;
    if (ui_button(ui, "export", "Export…", BUTTON_NORMAL, false)) action = PROFILE_EXPORT;
    if (ui_button(ui, "delete", "Delete", BUTTON_DANGER, false)) action = PROFILE_DELETE;
    ui_end(ui);
    ui_end(ui);
    return action;
}

static void profile_rows(Ui *ui, App *a, bool for_displaywidget, FileErrand *errand) {
    const Profiles *profiles = &a->profiles.list;
    ProfileAction action = PROFILE_LEFT_ALONE;
    size_t which = 0;
    for (size_t i = 0; i < profiles->count; i++) {
        ui_push_index(ui, (int)i);
        ProfileAction here = profile_row(ui, &profiles->at[i], a->monitors.count);
        ui_pop_index(ui);
        if (here) action = here, which = i;
    }
    if (!action) return;
    const char *name = ui_fmt(ui, "%s", profiles->at[which].name);
    switch (action) {
    case PROFILE_LEFT_ALONE: break;
    case PROFILE_APPLY: profiles_apply(a->monitors.active, name, false); break;
    case PROFILE_EXPORT: pick_file_to_export(errand, name, for_displaywidget); break;
    case PROFILE_DELETE: app_say(a, profiles_delete(&a->profiles, name)); break;
    }
}

static void saved_profiles_card(Ui *ui, App *a, ProfileDraft *draft, FileErrand *errand) {
    ui_card(ui, "Saved Profiles");
    name_line(ui, a, draft);
    profile_rows(ui, a, draft->for_displaywidget, errand);
    ui_switch_row(ui, "export-dwc-fmt", "Export in DisplayWidget Center format",
                  hint("Exports JSON compatible with official ASUS DisplayWidget Center."),
                  &draft->for_displaywidget, false);
    if (ui_button_row(ui, "import", "Import a profile",
                      hint("Load an AsusDisplay or official DisplayWidget Center .json export."),
                      "Import…", BUTTON_NORMAL, false))
        pick_file_to_import(errand);
    ui_end(ui);
}

void profiles_page(Ui *ui, App *a, Drafts *drafts) {
    saved_profiles_card(ui, a, &drafts->profile, &drafts->errand);
    schedule_card(ui, a, &drafts->entry);
    program_rules_card(ui, a, &drafts->rule);
}
