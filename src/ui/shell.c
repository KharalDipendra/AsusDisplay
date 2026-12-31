// The parts of the window below the title bar: sidebar, page, footer, messages and dialogs.
#include "shell.h"
#include "controls.h"
#include "ui_state.h"
#include "base/text.h"

#define PAGE_WIDTH 860.0f

void ui_window_body(Ui *ui) {
    ui_box(ui, (Box){.grow = true});
}

// ---- sidebar

void ui_sidebar(Ui *ui) {
    ui_box(ui, (Box){.id = ui_id(ui, "sidebar"),
                     .scroll = true,
                     .axis = DOWN,
                     .width = 208,
                     .gap = 2,
                     .pad = PAD_ALL(10),
                     .rigid = true,
                     .fill = ui->palette->surface,
                     .line = {.right = 1},
                     .border = ui->palette->border_subtle});
}

bool ui_nav_item(Ui *ui, const char *id, Icon icon, const char *label, bool active) {
    const Palette *palette = ui->palette;
    u32 item = ui_id(ui, id);
    Touch touch = ui_touch(ui, item);
    Color fill = active ? palette->overlay : 0;
    ui_box(ui, (Box){.id = item,
                     .cursor = CURSOR_HAND,
                     .focusable = true,
                     .height = 36,
                     .gap = 10,
                     .pad = {SPACE_3, 0, 10, 0},
                     .align = ALIGN_CENTER,
                     .radius = RADIUS_SM,
                     .fill = touch.hovered ? palette->hover : fill});
    ui_icon(ui, icon, 16, active ? palette->accent : palette->muted);
    ui_text_line(ui, label, TYPE_BODY, active ? WEIGHT_MEDIUM : WEIGHT_REGULAR,
                 active || touch.hovered ? palette->text : palette->subtle);
    ui_end(ui);
    return report_click(ui, touch);
}

void ui_sidebar_heading(Ui *ui, const char *title, const char *name) {
    ui_box(ui, (Box){.axis = DOWN, .gap = 2, .pad = {.bottom = SPACE_1}});
    ui_section_header(ui, title);
    if (!str_empty(name)) {
        ui_box(ui, (Box){.pad = PAD(SPACE_1, 0)});
        ui_text_line(ui, name, TYPE_META, WEIGHT_MEDIUM, ui->palette->subtle);
        ui_end(ui);
    }
    ui_end(ui);
}

void ui_sidebar_line(Ui *ui) {
    ui_box(ui, (Box){.axis = DOWN, .pad = PAD(0, SPACE_2)});
    ui_add(ui, NODE_BOX, (Box){.height = 1, .fill = ui->palette->border_subtle});
    ui_end(ui);
}

// ---- page and footer

void ui_content(Ui *ui) {
    ui_box(ui, (Box){.axis = DOWN, .grow = true});
}

void ui_page(Ui *ui, const char *id, const char *title) {
    ui_box(ui, (Box){.id = ui_id(ui, ui_fmt(ui, "page-%s", id)),
                     .scroll = true,
                     .axis = DOWN,
                     .grow = true});
    Node *column = ui_open(ui, (Box){.axis = DOWN,
                                     .gap = SPACE_6,
                                     .pad = PAD(SPACE_8, SPACE_6),
                                     .max_width = PAGE_WIDTH,
                                     .center = true});
    column->closes_parent = true;
    if (!str_empty(title)) ui_text(ui, title, TYPE_TITLE, WEIGHT_SEMIBOLD, ui->palette->text);
}

void ui_footer(Ui *ui) {
    ui_box(ui, (Box){.axis = DOWN,
                     .height = FOOTER_HEIGHT,
                     .pack = PACK_CENTER,
                     .fill = ui->palette->base,
                     .line = {.top = 1},
                     .border = ui->palette->border_subtle});
    Node *column = ui_open(
        ui, (Box){.axis = DOWN, .pad = PAD(SPACE_8, 0), .max_width = PAGE_WIDTH, .center = true});
    column->closes_parent = true;
}

void ui_banner(Ui *ui, Color dot, Color border, const char *title, const char *text) {
    const Palette *palette = ui->palette;
    ui_box(ui, (Box){.gap = SPACE_4,
                     .pad = PAD(SPACE_4, SPACE_3),
                     .align = ALIGN_CENTER,
                     .radius = RADIUS_LG,
                     .fill = palette->surface,
                     .border = border,
                     .border_width = 1});
    ui_box(ui, (Box){.gap = 10, .align = ALIGN_CENTER, .grow = true, .min_width = 140});
    ui_dot(ui, 8, dot);
    ui_box(ui, (Box){.axis = DOWN, .gap = 2, .grow = true});
    ui_text(ui, title, TYPE_BODY, WEIGHT_SEMIBOLD, palette->text);
    ui_text(ui, text, TYPE_META, WEIGHT_REGULAR, palette->subtle);
    ui_end(ui);
    ui_end(ui);
    Node *buttons = ui_open(ui, (Box){.gap = 6, .align = ALIGN_CENTER, .rigid = true});
    buttons->closes_parent = true;
}

void ui_message(Ui *ui, const char *title, const char *text) {
    const Palette *palette = ui->palette;
    ui_box(ui, (Box){.axis = DOWN,
                     .gap = 6,
                     .pad = PAD_ALL(SPACE_6),
                     .radius = RADIUS_LG,
                     .fill = palette->surface,
                     .border = palette->border_subtle,
                     .border_width = 1});
    ui_text(ui, title, TYPE_MESSAGE, WEIGHT_MEDIUM, palette->text);
    ui_text(ui, text, TYPE_NUM, WEIGHT_REGULAR, palette->subtle);
}

bool ui_message_button(Ui *ui, const char *id, const char *label) {
    ui_box(ui, (Box){.axis = DOWN, .pad = {.top = SPACE_2}});
    bool pressed = ui_button(ui, id, label, BUTTON_PRIMARY, false);
    ui_end(ui);
    return pressed;
}

// ---- above everything else

bool ui_toast(Ui *ui, const char *id, const char *text, bool error, const char *action,
              float lift) {
    const Palette *palette = ui->palette;
    ui_box(ui, (Box){.floating = FLOAT_BOTTOM_RIGHT, .pad = {.bottom = lift}});
    ui_box(ui, (Box){.id = ui_id(ui, id),
                     .gap = 10,
                     .pad = PAD(14, 10),
                     .max_width = 460,
                     .align = ALIGN_CENTER,
                     .radius = RADIUS_MD,
                     .fill = palette->overlay,
                     .border = error ? palette->love : palette->border_control,
                     .border_width = 1,
                     .shadow = SHADOW_LARGE});
    ui_dot(ui, 8, error ? palette->love : palette->foam);
    ui_text(ui, text, TYPE_NUM, WEIGHT_REGULAR, palette->text);
    bool pressed = false;
    if (action) pressed = ui_button(ui, ui_fmt(ui, "%s-action", id), action, BUTTON_PRIMARY, false);
    ui_end(ui);
    ui_end(ui);
    return pressed;
}

bool ui_dialog(Ui *ui, const char *id, float width, const char *title, const char *text) {
    const Palette *palette = ui->palette;
    u32 backdrop = ui_id(ui, id);
    bool left = ui_touch(ui, backdrop).pressed || ui_key(ui, 0, KEY_ESCAPE);
    ui_box(ui, (Box){.id = backdrop,
                     .floating = FLOAT_COVER,
                     .fill = palette->backdrop,
                     .align = ALIGN_CENTER,
                     .pack = PACK_CENTER});
    Node *panel = ui_open(ui, (Box){.id = ui_id(ui, ui_fmt(ui, "%s-panel", id)),
                                    .axis = DOWN,
                                    .gap = SPACE_3,
                                    .pad = PAD_ALL(20),
                                    .width = width,
                                    .radius = RADIUS_XL,
                                    .fill = palette->surface,
                                    .border = palette->border_control,
                                    .border_width = 1,
                                    .shadow = SHADOW_LARGE});
    panel->closes_parent = true;
    ui_text(ui, title, TYPE_DIALOG, WEIGHT_SEMIBOLD, palette->text);
    if (text) ui_text(ui, text, TYPE_NUM, WEIGHT_REGULAR, palette->subtle);
    return left && ui_acted(ui);
}

void ui_dialog_buttons(Ui *ui) {
    ui_box(ui, (Box){.gap = SPACE_2,
                     .pad = {.top = SPACE_2},
                     .align = ALIGN_CENTER,
                     .pack = PACK_END,
                     .wrap = true});
}
