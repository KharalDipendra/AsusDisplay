// Buttons, switches and other controls that take a click.
#include "controls.h"
#include "ui_state.h"

Box clickable_box(const Ui *ui, const char *id, bool disabled) {
    if (disabled) return (Box){.opacity = DISABLED_OPACITY, .align = ALIGN_CENTER, .rigid = true};
    return (Box){.id = ui_id(ui, id),
                 .cursor = CURSOR_HAND,
                 .focusable = true,
                 .align = ALIGN_CENTER,
                 .rigid = true};
}

bool report_click(Ui *ui, Touch touch) {
    return touch.clicked && ui_acted(ui);
}

// ---- buttons

typedef struct {
    Color fill, hover, text, border;
} ButtonColors;

static ButtonColors button_colors(const Palette *p, ButtonKind kind) {
    switch (kind) {
    case BUTTON_PRIMARY:
        return (ButtonColors){p->accent_soft, p->accent_hover, p->accent, p->accent};
    case BUTTON_DANGER: return (ButtonColors){p->love_soft, p->love_hover, p->love, p->love};
    default: return (ButtonColors){p->overlay, p->hover, p->text, p->border_control};
    }
}

bool ui_button(Ui *ui, const char *id, const char *label, ButtonKind kind, bool disabled) {
    ButtonColors colors = button_colors(ui->palette, kind);
    Box box = clickable_box(ui, id, disabled);
    Touch touch = ui_touch(ui, box.id);
    box.pack = PACK_CENTER;
    box.pad = PAD(SPACE_3, 6);
    box.min_height = CONTROL_HEIGHT;
    box.radius = RADIUS_SM;
    box.fill = touch.hovered ? colors.hover : colors.fill;
    box.border = colors.border;
    box.border_width = 1;
    ui_box(ui, box);
    ui_text_line(ui, label, TYPE_NUM, WEIGHT_MEDIUM, colors.text);
    ui_end(ui);
    return report_click(ui, touch);
}

bool ui_icon_button(Ui *ui, const char *id, Icon icon, bool disabled) {
    const Palette *palette = ui->palette;
    Box box = clickable_box(ui, id, disabled);
    Touch touch = ui_touch(ui, box.id);
    box.pack = PACK_CENTER;
    box.width = box.height = CONTROL_HEIGHT;
    box.radius = RADIUS_SM;
    box.fill = touch.hovered ? palette->hover : palette->overlay;
    box.border = touch.hovered ? palette->border_control : palette->border_subtle;
    box.border_width = 1;
    ui_box(ui, box);
    ui_icon(ui, icon, 13, palette->subtle);
    ui_end(ui);
    return report_click(ui, touch);
}

bool ui_swatch(Ui *ui, const char *id, Color color, bool active) {
    Box box = clickable_box(ui, id, false);
    Touch touch = ui_touch(ui, box.id);
    box.width = box.height = 24;
    box.radius = RADIUS_PILL;
    box.fill = color;
    box.border = active ? ui->palette->text : ui->palette->surface;
    box.border_width = 2;
    ui_box(ui, box);
    ui_end(ui);
    return report_click(ui, touch);
}

// ---- switch

bool ui_switch(Ui *ui, const char *id, bool *on, bool disabled) {
    const Palette *palette = ui->palette;
    Box box = clickable_box(ui, id, disabled);
    Touch touch = ui_touch(ui, box.id);
    box.min_height = CONTROL_HEIGHT; // more than the picture needs, to make it easy to hit
    ui_box(ui, box);
    ui_box(ui, (Box){.width = 40,
                     .height = 22,
                     .pad = PAD_ALL(3),
                     .align = ALIGN_CENTER,
                     .pack = *on ? PACK_END : PACK_START,
                     .radius = RADIUS_PILL,
                     .fill = *on ? palette->accent : palette->border_control});
    ui_dot(ui, 16, *on ? palette->base : palette->text);
    ui_end(ui);
    ui_end(ui);
    if (!report_click(ui, touch)) return false;
    *on = !*on;
    return true;
}

// ---- segmented

static bool segment(Ui *ui, const char *id, const char *label, bool active, bool disabled) {
    const Palette *palette = ui->palette;
    // The box around all of them is faded already.
    Box box = disabled ? (Box){.rigid = true} : clickable_box(ui, id, false);
    Touch touch = ui_touch(ui, box.id);
    box.pad = PAD(SPACE_3, 4);
    box.radius = RADIUS_SM;
    box.fill = active ? palette->overlay : 0;
    ui_box(ui, box);
    ui_text_line(ui, label, TYPE_NUM, active ? WEIGHT_MEDIUM : WEIGHT_REGULAR,
                 active || touch.hovered ? palette->text : palette->subtle);
    ui_end(ui);
    return report_click(ui, touch);
}

// Continues on a second line in a window too narrow for all of it.
bool ui_segmented(Ui *ui, const char *id, Options options, int *value, bool disabled) {
    const int current = *value;
    bool chosen = false;
    ui_box(ui, (Box){.gap = 2,
                     .pad = PAD_ALL(2),
                     .min_height = CONTROL_HEIGHT,
                     .align = ALIGN_CENTER,
                     .wrap = true,
                     .radius = RADIUS_MD,
                     .fill = ui->palette->base,
                     .border = ui->palette->border_control,
                     .border_width = 1,
                     .opacity = disabled ? DISABLED_OPACITY : 1});
    for (size_t i = 0; i < options.count; i++) {
        Option option = options.at[i];
        const char *segment_id = ui_fmt(ui, "%s-%d", id, option.value);
        if (!segment(ui, segment_id, option.label, option.value == current, disabled)) continue;
        *value = option.value;
        chosen = true;
    }
    ui_end(ui);
    return chosen;
}
