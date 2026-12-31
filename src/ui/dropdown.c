// The dropdown: a button with the current option on it, and a menu of all of them below it.
#include "dropdown.h"
#include "controls.h"
#include "shell.h"
#include "ui_state.h"

#define MENU_MAX_HEIGHT 320.0f
#define DROPDOWN_MAX_WIDTH 420.0f

bool menu_has(const Menu *menu, const Hit *hit) {
    if (!hit) return false;
    return hit->id == menu->open || hit->layer == LAYER_MENU || hit->layer == LAYER_DIALOG_MENU;
}

void ui_close_menu(Ui *ui) {
    ui->menu.open = 0;
}

static void toggle_menu(Menu *menu, u32 dropdown, int current) {
    menu->open = menu->open == dropdown ? 0 : dropdown;
    menu->highlighted = current;
    menu->reveal = menu->open != 0;
}

// ---- around a frame

// Otherwise the last event moved the highlight, and it has yet to be revealed.
void menu_next_frame(Menu *menu, bool take) {
    if (take) menu->reveal = false;
    menu->reveal_id = 0;
}

void menu_match_picture(Ui *ui) {
    Menu *menu = &ui->menu;
    const Hit *option = hits_find(&ui->hits, menu->reveal_id);
    if (option) {
        scroll_into_view(ui, option);
        ui_refresh(ui);
    }
    if (!hits_find(&ui->hits, menu->open)) menu->open = 0;
}

// ---- the menu

// Moves the highlight. Returns true when Enter or Space chose what is highlighted.
static bool answer_to_keys(Ui *ui, int option_count) {
    Menu *menu = &ui->menu;
    const int before = menu->highlighted, last = option_count - 1;
    if (ui_key(ui, 0, KEY_ESCAPE))
        ui_close_menu(ui);
    else if (ui_key(ui, 0, KEY_ENTER) || ui_key(ui, 0, KEY_SPACE))
        return menu->highlighted >= 0;
    else if (ui_key(ui, 0, KEY_DOWN))
        menu->highlighted = MIN(menu->highlighted + 1, last);
    else if (ui_key(ui, 0, KEY_UP))
        menu->highlighted = MAX(menu->highlighted - 1, 0);
    else if (ui_key(ui, 0, KEY_HOME))
        menu->highlighted = 0;
    else if (ui_key(ui, 0, KEY_END))
        menu->highlighted = last;
    if (menu->highlighted != before) menu->reveal = true;
    return false;
}

static bool menu_option(Ui *ui, u32 id, const char *label, bool current, bool highlighted) {
    const Palette *palette = ui->palette;
    Touch touch = ui_touch(ui, id);
    bool lit = ui->input.by_keyboard ? highlighted : touch.hovered;
    Color fill = current ? palette->accent_soft : 0;
    ui_box(ui, (Box){.id = id,
                     .cursor = CURSOR_HAND,
                     .gap = SPACE_2,
                     .pad = PAD(10, 6),
                     .align = ALIGN_CENTER,
                     .pack = PACK_BETWEEN,
                     .radius = 5,
                     .fill = lit ? palette->hover : fill});
    ui_text_line(ui, label, TYPE_NUM, current ? WEIGHT_MEDIUM : WEIGHT_REGULAR,
                 current ? palette->accent : palette->text);
    if (current) ui_icon(ui, ICON_CHECK, 12, palette->accent);
    ui_end(ui);
    return report_click(ui, touch);
}

// Returns the number of the option that was chosen, or -1.
static int show_menu(Ui *ui, const char *id, float width, Options options, int current) {
    Menu *menu = &ui->menu;
    int chosen = answer_to_keys(ui, (int)options.count) ? menu->highlighted : -1;
    ui_box(ui, (Box){.id = ui_id(ui, ui_fmt(ui, "%s-menu", id)),
                     .floating = FLOAT_BELOW,
                     .scroll = true,
                     .axis = DOWN,
                     .min_width = width,
                     .max_height = MENU_MAX_HEIGHT,
                     .pad = PAD_ALL(SPACE_1),
                     .radius = RADIUS_MD,
                     .fill = ui->palette->surface,
                     .border = ui->palette->border_control,
                     .border_width = 1,
                     .shadow = SHADOW_LARGE});
    for (int i = 0; i < (int)options.count; i++) {
        u32 option_id = ui_id(ui, ui_fmt(ui, "%s-option-%d", id, i));
        if (!ui->input.by_keyboard && ui->input.hovered == option_id) menu->highlighted = i;
        bool highlighted = menu->highlighted == i;
        if (menu_option(ui, option_id, options.at[i].label, i == current, highlighted)) chosen = i;
        if (highlighted && menu->reveal) menu->reveal_id = option_id;
    }
    ui_end(ui);
    return chosen;
}

// ---- the dropdown

static int find_option(Options options, int value) {
    for (size_t i = 0; i < options.count; i++)
        if (options.at[i].value == value) return (int)i;
    return -1;
}

static bool wants_toggle(Ui *ui, u32 id) {
    Touch touch = ui_touch(ui, id);
    if (touch.clicked) return true;
    bool is_open = ui->menu.open == id;
    return touch.focused && !is_open && (ui_key(ui, 0, KEY_DOWN) || ui_key(ui, 0, KEY_UP));
}

bool ui_dropdown_sized(Ui *ui, const char *id, float width, Options options, int *value,
                       const char *placeholder, bool disabled) {
    const Palette *palette = ui->palette;
    const int current = find_option(options, *value);
    Box box = clickable_box(ui, id, disabled);
    if (wants_toggle(ui, box.id)) toggle_menu(&ui->menu, box.id, current);
    bool is_open = box.id && ui->menu.open == box.id;
    box.pack = PACK_BETWEEN;
    box.gap = SPACE_2;
    box.pad = PAD(SPACE_3, 6);
    box.min_width = width;
    box.max_width = MAX(width, DROPDOWN_MAX_WIDTH);
    box.min_height = CONTROL_HEIGHT;
    box.radius = RADIUS_SM;
    box.fill = ui_touch(ui, box.id).hovered ? palette->hover : palette->overlay;
    box.border = is_open ? palette->accent : palette->border_control;
    box.border_width = 1;

    ui_box(ui, box);
    if (!placeholder) placeholder = "Select…";
    ui_text_line(ui, current >= 0 ? options.at[current].label : placeholder, TYPE_NUM,
                 WEIGHT_REGULAR, current >= 0 ? palette->text : palette->subtle);
    ui_icon(ui, ICON_CHEVRON, 14, palette->subtle);
    int chosen = is_open ? show_menu(ui, id, width, options, current) : -1;
    ui_end(ui);
    if (chosen < 0) return false;
    *value = options.at[chosen].value;
    ui_close_menu(ui);
    return ui_acted(ui);
}

bool ui_dropdown(Ui *ui, const char *id, Options options, int *value, const char *placeholder,
                 bool disabled) {
    return ui_dropdown_sized(ui, id, DROPDOWN_WIDTH, options, value, placeholder, disabled);
}
