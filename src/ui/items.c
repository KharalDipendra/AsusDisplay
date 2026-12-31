// Texts, icons and other things to look at, and plain boxes to arrange things in.
#include "rows.h"
#include "ui_state.h"
#include "base/text.h"

#define DIMMED_OPACITY 0.45f

// ---- texts and icons

static void add_text(Ui *ui, const char *text, float size, Weight weight, Color color,
                     bool one_line) {
    Node *node = ui_add(ui, NODE_TEXT, (Box){0});
    node->text = (TextNode){
        .line = text_shape(ui->text, text ? text : "", weight, size * ui->scale),
        .line_height = text_line_height(size, ui->scale),
        .color = color,
        .one_line = one_line};
}

void ui_text(Ui *ui, const char *text, float size, Weight weight, Color color) {
    add_text(ui, text, size, weight, color, false);
}

void ui_text_line(Ui *ui, const char *text, float size, Weight weight, Color color) {
    add_text(ui, text, size, weight, color, true);
}

void ui_icon(Ui *ui, Icon icon, float size, Color color) {
    Box box = {.width = size, .height = size, .rigid = true, .center = true};
    ui_add(ui, NODE_ICON, box)->icon = (IconNode){icon, color};
}

void ui_dot(Ui *ui, float size, Color color) {
    ui_add(ui, NODE_BOX,
           (Box){.width = size,
                 .height = size,
                 .rigid = true,
                 .center = true,
                 .fill = color,
                 .radius = RADIUS_PILL});
}

// Titles of cards and sections are shown in capitals. They are ASCII; anything else stays as it is.
static const char *capitals(Ui *ui, const char *text) {
    char *copy = str_dup(ui_arena(ui), text);
    for (char *p = copy; *p; p++)
        *p = (char)to_upper(*p);
    return copy;
}

void ui_section_header(Ui *ui, const char *title) {
    ui_box(ui, (Box){.pad = PAD(SPACE_1, 0)});
    ui_text_line(ui, capitals(ui, title), TYPE_SECTION, WEIGHT_SEMIBOLD, ui->palette->subtle);
    ui_end(ui);
}

void ui_pill(Ui *ui, const char *label, Color color, float size, Pad pad) {
    ui_box(ui, (Box){.pad = pad,
                     .rigid = true,
                     .radius = RADIUS_PILL,
                     .fill = ui->palette->overlay,
                     .border = ui->palette->border_subtle,
                     .border_width = 1});
    ui_text_line(ui, label, size, WEIGHT_MEDIUM, color);
    ui_end(ui);
}

void ui_badge(Ui *ui, const char *label, Color color) {
    ui_pill(ui, label, color, TYPE_META, PAD(SPACE_2, 2));
}

// ---- boxes

void ui_hbox(Ui *ui, float gap) {
    ui_box(ui, (Box){.gap = gap, .align = ALIGN_CENTER});
}

void ui_hbox_fill(Ui *ui, float gap) {
    ui_box(ui, (Box){.gap = gap, .align = ALIGN_CENTER, .grow = true});
}

void ui_hbox_wrap(Ui *ui, float gap) {
    ui_box(ui, (Box){.gap = gap, .align = ALIGN_CENTER, .pack = PACK_END, .wrap = true});
}

void ui_vbox(Ui *ui, float gap) {
    ui_box(ui, (Box){.axis = DOWN, .gap = gap, .align = ALIGN_CENTER});
}

void ui_slot(Ui *ui, float width, float height) {
    ui_box(ui, (Box){.width = width, .height = height, .rigid = true});
}

void ui_space(Ui *ui, float width, float height) {
    ui_add(ui, NODE_BOX, (Box){.width = width, .height = height, .rigid = true});
}

void ui_dim(Ui *ui, bool dimmed) {
    const Node *around = ui->tree.current;
    row_begin(ui);
    Node *node = ui_open(
        ui, (Box){.axis = DOWN, .gap = around->box.gap, .opacity = dimmed ? DIMMED_OPACITY : 1});
    node->holds_rows = around->holds_rows;
}
