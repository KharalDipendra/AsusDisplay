// The title bar: the app's name, the monitors, the toolbar, and what the system would otherwise
// draw. Its free parts move the window.
#include "controls.h"
#include "shell.h"
#include "ui_state.h"
#include "base/text.h"

#define TITLE_BAR_HEIGHT 40.0f
#define CLOSE_RED 0xffc42b1cu
#define WHITE 0xffffffffu

// ---- moving the window

// Not before the mouse has moved a little, so that a click or double click does not.
static void move_window(Ui *ui, Touch bar) {
    Input *input = &ui->input;
    if (bar.pressed && input->clicks >= 2) {
        ui->window.ask = (WindowAsk){.kind = ASK_MAXIMIZE};
        input->held = 0;
        return;
    }
    const int least = 3; // pixels
    int dx = input->mouse_x - input->start_x, dy = input->mouse_y - input->start_y;
    if (!bar.held || !input->now.pointing || dx * dx + dy * dy < least * least) return;
    ui->window.ask = (WindowAsk){.kind = ASK_MOVE};
    input->held = 0; // the system has the mouse from here on
}

WindowAsk ui_window_ask(Ui *ui) {
    WindowAsk ask = ui->window.ask;
    ui->window.ask = (WindowAsk){0};
    return ask;
}

// ---- left side

void ui_title_bar(Ui *ui, const char *title, bool maximized) {
    const Palette *palette = ui->palette;
    u32 id = ui_id(ui, "title-bar");
    ui->window.drawn = true;
    ui->window.maximized = maximized;
    move_window(ui, ui_touch(ui, id));
    window_edges_touch(ui);
    ui_box(ui, (Box){.id = id,
                     .height = TITLE_BAR_HEIGHT,
                     .align = ALIGN_CENTER,
                     .fill = palette->surface,
                     .line = {.bottom = 1},
                     .border = palette->border_subtle});
    ui_box(ui,
           (Box){.gap = SPACE_2, .pad = {14, 0, SPACE_4, 0}, .align = ALIGN_CENTER, .rigid = true});
    ui_icon(ui, ICON_LOGO, 18, palette->accent);
    ui_text_line(ui, title, TYPE_NUM, WEIGHT_SEMIBOLD, palette->text);
    ui_end(ui);
    ui_hbox(ui, SPACE_1); // for the tabs
}

bool ui_monitor_tab(Ui *ui, const char *id, const char *name, const char *note, Color dot,
                    bool active) {
    const Palette *palette = ui->palette;
    u32 tab = ui_id(ui, id);
    Touch touch = ui_touch(ui, tab);
    Color fill = active ? palette->overlay : 0;
    ui_box(ui, (Box){.id = tab,
                     .cursor = CURSOR_HAND,
                     .focusable = true,
                     .height = 28,
                     .gap = SPACE_2,
                     .pad = PAD(10, 0),
                     .align = ALIGN_CENTER,
                     .radius = RADIUS_SM,
                     .fill = touch.hovered ? palette->hover : fill});
    ui_dot(ui, 7, dot);
    Weight weight = active ? WEIGHT_MEDIUM : WEIGHT_REGULAR;
    ui_text_line(ui, name, TYPE_NUM, weight,
                 active || touch.hovered ? palette->text : palette->subtle);
    if (!str_empty(note)) ui_text_line(ui, note, TYPE_SECTION, weight, palette->muted);
    ui_end(ui);
    return report_click(ui, touch);
}

// ---- right side

static void window_button(Ui *ui, const char *id, Icon icon, AskKind ask) {
    const Palette *palette = ui->palette;
    u32 button = ui_id(ui, id);
    Touch touch = ui_touch(ui, button);
    Color fill = 0, color = palette->subtle;
    if (touch.hovered) {
        fill = ask == ASK_CLOSE ? CLOSE_RED : palette->hover;
        color = ask == ASK_CLOSE ? WHITE : palette->text;
    }
    ui_box(ui, (Box){.id = button,
                     .width = 46,
                     .align = ALIGN_CENTER,
                     .pack = PACK_CENTER,
                     .rigid = true,
                     .fill = fill});
    ui_icon(ui, icon, 14, color);
    ui_end(ui);
    if (touch.clicked) ui->window.ask = (WindowAsk){.kind = ask};
}

void ui_title_bar_right(Ui *ui) {
    ui_end(ui); // the tabs
    ui_add(ui, NODE_BOX, (Box){.grow = true});
    Node *tools = ui_open(
        ui, (Box){.gap = SPACE_1, .pad = {0, 0, 6, 0}, .align = ALIGN_CENTER, .rigid = true});
    tools->closes_parent = true;

    ui_reopen(ui, tools->parent);
    ui_box(ui, (Box){.height = TITLE_BAR_HEIGHT - 1, .rigid = true});
    window_button(ui, "win-min", ICON_MINIMIZE, ASK_MINIMIZE);
    window_button(ui, "win-max", ui->window.maximized ? ICON_RESTORE : ICON_MAXIMIZE, ASK_MAXIMIZE);
    window_button(ui, "win-close", ICON_CLOSE, ASK_CLOSE);
    ui_reopen(ui, tools); // the toolbar buttons that follow stand left of these
}

Rect ui_maximize_button(const Ui *ui) {
    const Hit *button = hits_find(&ui->hits, ui_id(ui, "win-max"));
    return button ? button->at : (Rect){0};
}

bool ui_toolbar_button(Ui *ui, const char *id, Icon icon, const char *label) {
    const Palette *palette = ui->palette;
    Box box = clickable_box(ui, id, false);
    Touch touch = ui_touch(ui, box.id);
    box.pad = PAD(10, 0);
    box.gap = 6;
    box.min_height = CONTROL_HEIGHT;
    box.radius = RADIUS_SM;
    box.fill = touch.hovered ? palette->hover : 0;
    ui_box(ui, box);
    ui_icon(ui, icon, 14, palette->subtle);
    ui_text_line(ui, label, TYPE_NUM, WEIGHT_REGULAR,
                 touch.hovered ? palette->text : palette->subtle);
    ui_end(ui);
    return report_click(ui, touch);
}
