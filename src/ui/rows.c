// Cards and their rows.
#include "rows.h"
#include "ui_state.h"
#include "base/text.h"

Hint hint(const char *text) {
    return (Hint){text, HINT_PLAIN};
}

Hint hint_warning(const char *text) {
    return (Hint){text, HINT_WARNING};
}

Hint hint_error(const char *text) {
    return (Hint){text, HINT_ERROR};
}

static Color hint_color(const Palette *palette, HintTone tone) {
    switch (tone) {
    case HINT_WARNING: return palette->gold;
    case HINT_ERROR: return palette->love;
    default: return palette->subtle;
    }
}

// ---- cards and rows

void ui_card(Ui *ui, const char *title) {
    ui_box(ui, (Box){.axis = DOWN, .gap = SPACE_2});
    if (!str_empty(title)) ui_section_header(ui, title);
    Node *panel = ui_open(ui, (Box){.axis = DOWN,
                                    .radius = RADIUS_LG,
                                    .fill = ui->palette->surface,
                                    .border = ui->palette->border_subtle,
                                    .border_width = 1});
    panel->holds_rows = panel->closes_parent = true;
}

void row_begin(Ui *ui) {
    Node *card = ui->tree.current;
    if (!card->holds_rows) return;
    if (card->row_count > 0)
        ui_add(ui, NODE_BOX, (Box){.height = 1, .fill = ui->palette->border_subtle});
    card->row_count++;
}

void ui_card_item(Ui *ui) {
    row_begin(ui);
    ui_box(ui, (Box){.gap = SPACE_6,
                     .pad = PAD(SPACE_4, SPACE_3),
                     .min_height = ROW_MIN_HEIGHT,
                     .align = ALIGN_CENTER,
                     .pack = PACK_BETWEEN});
}

void ui_row_badged(Ui *ui, const char *label, Hint hint, const char *badge, Color badge_color) {
    ui_card_item(ui);
    ui_box(ui, (Box){.axis = DOWN, .gap = 2, .grow = true, .min_width = 120});
    ui_hbox(ui, SPACE_2);
    ui_text(ui, label, TYPE_BODY, WEIGHT_MEDIUM, ui->palette->text);
    if (badge) ui_pill(ui, badge, badge_color, TYPE_BADGE, PAD(6, 1));
    ui_end(ui);
    if (hint.text)
        ui_text(ui, hint.text, TYPE_META, WEIGHT_REGULAR, hint_color(ui->palette, hint.tone));
    ui_end(ui);
}

void ui_row(Ui *ui, const char *label, Hint hint) {
    ui_row_badged(ui, label, hint, NULL, 0);
}

// ---- rows in one call

void ui_value_row(Ui *ui, const char *label, Hint hint, const char *value, Color color) {
    ui_row(ui, label, hint);
    ui_text(ui, value, TYPE_NUM, WEIGHT_REGULAR, color);
    ui_end(ui);
}

bool ui_button_row(Ui *ui, const char *id, const char *label, Hint hint, const char *button,
                   ButtonKind kind, bool disabled) {
    ui_row(ui, label, hint);
    bool pressed = ui_button(ui, id, button, kind, disabled);
    ui_end(ui);
    return pressed;
}

bool ui_switch_row(Ui *ui, const char *id, const char *label, Hint hint, bool *on, bool disabled) {
    ui_row(ui, label, hint);
    bool changed = ui_switch(ui, id, on, disabled);
    ui_end(ui);
    return changed;
}

bool ui_slider_row(Ui *ui, const char *id, const char *label, Hint hint, int *value, int max,
                   const char *readout, bool disabled) {
    ui_row(ui, label, hint);
    bool changed = ui_slider(ui, id, value, max, readout, disabled);
    ui_end(ui);
    return changed;
}

bool ui_segmented_row(Ui *ui, const char *id, const char *label, Hint hint, Options options,
                      int *value, bool disabled) {
    ui_row(ui, label, hint);
    bool chosen = ui_segmented(ui, id, options, value, disabled);
    ui_end(ui);
    return chosen;
}

bool ui_dropdown_row(Ui *ui, const char *id, const char *label, Hint hint, Options options,
                     int *value, const char *placeholder, bool disabled) {
    ui_row(ui, label, hint);
    bool chosen = ui_dropdown(ui, id, options, value, placeholder, disabled);
    ui_end(ui);
    return chosen;
}
