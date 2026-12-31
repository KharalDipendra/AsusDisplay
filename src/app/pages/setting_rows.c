#include "setting_rows.h"
#include "pages.h"
#include "app/monitors_edit.h"
#include "base/text.h"
#include <string.h>

// More choices than fit side by side go in a menu.
enum { SEGMENTS_MAX = 4, SEGMENTS_TEXT_MAX = 28 };

// ---- what a row says

const char *setting_text(Ui *ui, const Row *r) {
    if (r->state.lack) return "";
    char *text = NEW_ARRAY(ui_arena(ui), char, READING_TEXT);
    reading_text(r->state.setting, &r->state.now, text);
    return text;
}

Hint setting_hint(Ui *ui, const App *a, const Row *r) {
    const MonitorView *m = monitors_active(&a->monitors);
    char room[160];
    const char *lock = row_lock_text(m, r, computer_sends_hdr(&a->computer, &m->info), room);
    if (lock) return hint_warning(ui_fmt(ui, "%s", lock));
    const char *note = r->state.setting->note;
    return note ? hint(note) : NO_HINT;
}

void setting_row_open(Ui *ui, const Row *r, Hint hint) {
    const char *badge = row_is_syncing(r) ? "Syncing…" : NULL;
    ui_row_badged(ui, r->state.setting->label, hint, badge, ui_colors(ui)->foam);
}

const char *setting_readout(Ui *ui, const Row *r) {
    const Reading *now = &r->state.now;
    if (r->state.lack || (!now->lock && now->scale.unit == UNIT_PLAIN)) return NULL;
    const char *text = setting_text(ui, r);
    const char *more = strstr(text, " (");
    return more ? str_dupn(ui_arena(ui), text, (size_t)(more - text)) : text;
}

// ---- controls

// A setting that the monitor lacks is at 0.
static Vcp shown_numbers(const Row *r) {
    return r->state.lack ? (Vcp){0} : reading_numbers(r->state.setting, &r->state.now);
}

static void slider(Ui *ui, App *a, const Row *r, bool disabled) {
    Vcp shown = shown_numbers(r);
    int value = shown.current;
    if (ui_slider(ui, "slider", &value, shown.max, setting_readout(ui, r), disabled))
        app_edit(a, r->state.setting->id, (u16)value);
}

static void on_off_switch(Ui *ui, App *a, const Row *r, bool disabled) {
    bool on = !r->state.lack && r->state.now.value;
    if (ui_switch(ui, "switch", &on, disabled)) app_edit(a, r->state.setting->id, on);
}

static void menu_or_segments(Ui *ui, App *a, const Row *r, const RowChoices *choices,
                             bool disabled) {
    Option options[CHOICES_MAX];
    size_t text = 0;
    for (size_t i = 0; i < choices->count; i++) {
        options[i] = (Option){choices->at[i]->value, choices->at[i]->label};
        text += strlen(choices->at[i]->label);
    }
    bool fits = choices->count <= SEGMENTS_MAX && text <= SEGMENTS_TEXT_MAX;
    Options all = {options, choices->count};
    const Choice *chosen = row_chosen(r);
    int value = chosen ? chosen->value : -1;
    bool picked = fits ? ui_segmented(ui, "choice", all, &value, disabled)
                       : ui_dropdown(ui, "choice", all, &value, NULL, disabled);
    if (picked) app_edit(a, r->state.setting->id, (u16)value);
}

static const Choice *choice_called(const RowChoices *choices, const char *name) {
    for (size_t i = 0; i < choices->count; i++)
        if (str_eq(choices->at[i]->name, name)) return choices->at[i];
    return NULL;
}

static void choice(Ui *ui, App *a, const Row *r, bool disabled) {
    RowChoices choices = row_choices(r);
    const Choice *on = choice_called(&choices, "on"), *off = choice_called(&choices, "off");
    if (choices.count != 2 || !on || !off) {
        menu_or_segments(ui, a, r, &choices, disabled);
        return;
    }
    bool is_on = row_chosen(r) == on;
    if (ui_switch(ui, "switch", &is_on, disabled))
        app_edit(a, r->state.setting->id, is_on ? on->value : off->value);
}

static void action_buttons(Ui *ui, App *a, const Row *r, bool disabled) {
    const Setting *s = r->state.setting;
    ButtonKind kind = s->flags & ASKS_FIRST ? BUTTON_DANGER : BUTTON_NORMAL;
    RowChoices choices = row_choices(r);
    ui_hbox_wrap(ui, 6);
    for (size_t i = 0; i < choices.count; i++) {
        const Choice *c = choices.at[i];
        if (ui_button(ui, ui_fmt(ui, "action-%u", c->value), c->label, kind, disabled))
            app_edit(a, s->id, c->value);
    }
    ui_end(ui);
}

static void arrow(Ui *ui, App *a, const Row *r, const char *label, const char *direction,
                  bool disabled) {
    RowChoices choices = row_choices(r);
    const Choice *c = choice_called(&choices, direction);
    if (ui_button(ui, direction, label, BUTTON_NORMAL, disabled || !c))
        app_edit(a, r->state.setting->id, c->value);
}

static void arrows(Ui *ui, App *a, const Row *r, bool disabled) {
    ui_vbox(ui, SPACE_1);
    arrow(ui, a, r, "↑", "up", disabled);
    ui_hbox(ui, SPACE_1);
    arrow(ui, a, r, "←", "left", disabled);
    ui_space(ui, 28, 0);
    arrow(ui, a, r, "→", "right", disabled);
    ui_end(ui);
    arrow(ui, a, r, "↓", "down", disabled);
    ui_end(ui);
}

// For a switch that starts something and goes off by itself.
static void run_button(Ui *ui, App *a, const Row *r, bool disabled) {
    const Setting *s = r->state.setting;
    if (ui_button(ui, "run", ui_fmt(ui, "Run %s…", s->label), BUTTON_DANGER, disabled))
        app_edit(a, s->id, 1);
}

static void control(Ui *ui, App *a, const Row *r) {
    const Setting *s = r->state.setting;
    bool disabled = !row_is_usable(r);
    switch (s->kind) {
    case SLIDER: slider(ui, a, r, disabled); break;
    case CHOICE: choice(ui, a, r, disabled); break;
    case SWITCH:
        if (s->flags & ASKS_FIRST)
            run_button(ui, a, r, disabled);
        else
            on_off_switch(ui, a, r, disabled);
        break;
    case ACTION:
        if (s->id == SETTING_GAMEPLUS_POSITION)
            arrows(ui, a, r, disabled);
        else
            action_buttons(ui, a, r, disabled);
        break;
    case INFO:
        ui_text_line(ui, setting_text(ui, r), TYPE_BODY, WEIGHT_REGULAR, ui_colors(ui)->subtle);
        break;
    }
}

// ---- the row

static void control_with_undo(Ui *ui, App *a, const Row *r) {
    const MonitorsView *v = &a->monitors;
    bool undo = false;
    ui_hbox(ui, SPACE_2);
    // The place for the button is always there, so the control does not move away under the mouse
    // when the button appears.
    ui_slot(ui, CONTROL_HEIGHT, CONTROL_HEIGHT);
    if (row_is_changed(v, monitors_active(v), r))
        undo = ui_icon_button(ui, "undo", ICON_UNDO, false);
    ui_end(ui);
    control(ui, a, r);
    ui_end(ui);
    if (undo) app_revert(a, r->state.setting->id);
}

static void control_with_way_out(Ui *ui, App *a, const Row *r) {
    ui_hbox_wrap(ui, SPACE_2);
    if (ui_button(ui, "switch-to-user", "Switch to User", BUTTON_PRIMARY, false))
        monitors_choose_user_temperature(&a->monitors);
    control(ui, a, r);
    ui_end(ui);
}

void setting_row(Ui *ui, App *a, const Row *r) {
    // The controls of all rows have the same ids. The setting's number tells them apart.
    ui_push_index(ui, (int)r->state.setting->id);
    setting_row_open(ui, r, setting_hint(ui, a, r));
    if (r->state.now.lock == LOCK_NEEDS_USER_TEMPERATURE)
        control_with_way_out(ui, a, r);
    else if (r->state.has_base)
        control_with_undo(ui, a, r);
    else
        control(ui, a, r);
    ui_end(ui);
    ui_pop_index(ui);
}

// ---- which settings go where

static void add_in_place(RowList *list, size_t first, const Row *r) {
    size_t i = list->count++;
    for (; i > first; i--) {
        if (setting_place(list->at[i - 1]->state.setting) <= setting_place(r->state.setting)) break;
        list->at[i] = list->at[i - 1];
    }
    list->at[i] = r;
}

static void add_rows(RowList *list, const MonitorView *m, Page page, bool lacking) {
    size_t first = list->count;
    for (SettingId id = 0; id < SETTING_COUNT; id++) {
        const Row *r = &m->rows[id];
        if (!r->state.setting || (r->state.lack != LACK_NOTHING) != lacking) continue;
        if (setting_page(id) == page && !setting_is_hidden(id)) add_in_place(list, first, r);
    }
}

RowList rows_on_page(const MonitorView *m, Page page) {
    RowList list = {.count = 0};
    add_rows(&list, m, page, false);
    add_rows(&list, m, page, true);
    return list;
}

const Row *row_in(const RowList *list, SettingId id) {
    for (size_t i = 0; i < list->count; i++)
        if (list->at[i]->state.setting->id == id) return list->at[i];
    return NULL;
}

static const char *section_of(const RowList *list, size_t i) {
    return setting_section(list->at[i]->state.setting->id);
}

static bool is_first_of_section(const RowList *list, size_t i) {
    for (size_t before = 0; before < i; before++)
        if (str_eq(section_of(list, before), section_of(list, i))) return false;
    return true;
}

// A card for each heading, in the order in which the headings first come up.
void plain_page(Ui *ui, App *a, Page page) {
    RowList list = rows_on_page(monitors_active(&a->monitors), page);
    const char *page_name = page_label(page, LANGUAGE_EN);
    for (size_t first = 0; first < list.count; first++) {
        if (!is_first_of_section(&list, first)) continue;
        const char *section = section_of(&list, first);
        ui_card(ui, str_eq(section, page_name) ? NULL : section);
        for (size_t i = first; i < list.count; i++)
            if (str_eq(section_of(&list, i), section)) setting_row(ui, a, list.at[i]);
        ui_end(ui);
    }
}
