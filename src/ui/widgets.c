// Texts, cards, rows, buttons, sliders and menus. All of them are made of boxes and what ui_touch()
// says about them.
#include "core.h"
#include "base/text.h"
#include <stdlib.h>

#define DIMMED_OPACITY 0.45f
#define MENU_MAX_HEIGHT 320.0f

u32 open_menu;
static int menu_cursor; // the highlighted option of the open menu

// ---- texts and plain boxes

static void add_text(const char *s, float size, Weight weight, Color color, bool one_line,
                     bool grow) {
    Node *n = ui_add(NODE_TEXT, (Box){.grow = grow});
    n->text = text_shape(s ? s : "", weight, size * ui_scale());
    n->line_height = text_height(size, ui_scale());
    n->color = color;
    n->one_line = one_line;
}
void ui_text(const char *s, float size, Weight weight, Color color) {
    add_text(s, size, weight, color, false, false);
}
void ui_text_line(const char *s, float size, Weight weight, Color color) {
    add_text(s, size, weight, color, true, false);
}

void ui_icon(Icon icon, float size, Color color) {
    Node *n = ui_add(NODE_ICON,
                     (Box){.width = size, .height = size, .rigid = true, .center = true});
    n->icon = icon;
    n->color = color;
}

void ui_dot(float size, Color color) {
    ui_add(NODE_BOX, (Box){.width = size,
                           .height = size,
                           .rigid = true,
                           .center = true,
                           .fill = color,
                           .radius = RADIUS_PILL});
}

void ui_hbox(float gap) {
    ui_box((Box){.gap = gap, .align = ALIGN_CENTER});
}
void ui_hbox_fill(float gap) {
    ui_box((Box){.gap = gap, .align = ALIGN_CENTER, .grow = true});
}
void ui_hbox_wrap(float gap) {
    ui_box((Box){.gap = gap, .align = ALIGN_CENTER, .pack = PACK_END, .wrap = true});
}
void ui_space(float width, float height) {
    ui_add(NODE_BOX, (Box){.width = width, .height = height, .rigid = true});
}

// Titles of cards and sections are shown in capitals. They are ASCII; anything else stays as it is.
static const char *capitals(const char *s) {
    char *up = str_dup(ui_arena(), s);
    for (char *p = up; *p; p++)
        *p = (char)to_upper(*p);
    return up;
}
void ui_section_header(const char *title) {
    ui_box((Box){.pad = PAD(SPACE_1, 0)});
    ui_text_line(capitals(title), TYPE_SECTION, WEIGHT_SEMIBOLD, palette->subtle);
    ui_end();
}

static void pill(const char *label, Color color, Pad pad, float size) {
    ui_box((Box){.pad = pad,
                 .rigid = true,
                 .radius = RADIUS_PILL,
                 .fill = palette->overlay,
                 .border = palette->border_subtle,
                 .border_width = 1});
    ui_text_line(label, size, WEIGHT_MEDIUM, color);
    ui_end();
}
void ui_badge(const char *label, Color color) {
    pill(label, color, PAD(SPACE_2, 2), TYPE_META);
}

// ---- cards and rows

Hint hint(const char *text) {
    return (Hint){text, palette->subtle};
}
Hint hint_warning(const char *text) {
    return (Hint){text, palette->gold};
}
Hint hint_error(const char *text) {
    return (Hint){text, palette->love};
}

void ui_card(const char *title) {
    ui_box((Box){.axis = DOWN, .gap = SPACE_2});
    if (!str_empty(title)) ui_section_header(title);
    Node *panel = ui_open((Box){.axis = DOWN,
                                .radius = RADIUS_LG,
                                .fill = palette->surface,
                                .border = palette->border_subtle,
                                .border_width = 1});
    panel->holds_rows = panel->closes_parent = true;
}

// Called before every row of a card: all but the first have a line above them.
static void begin_row(void) {
    Node *card = ui_current();
    if (!card->holds_rows) return;
    if (card->rows++) ui_add(NODE_BOX, (Box){.height = 1, .fill = palette->border_subtle});
}

void ui_dim(bool dimmed) {
    Node *around = ui_current();
    begin_row();
    Node *n = ui_open(
        (Box){.axis = DOWN, .gap = around->box.gap, .opacity = dimmed ? DIMMED_OPACITY : 1});
    n->holds_rows = around->holds_rows;
}

void ui_card_item(void) {
    begin_row();
    ui_box((Box){.gap = SPACE_6,
                 .pad = PAD(SPACE_4, SPACE_3),
                 .min_height = ROW_MIN_HEIGHT,
                 .align = ALIGN_CENTER,
                 .pack = PACK_BETWEEN});
}

void ui_row_badged(const char *label, Hint h, const char *badge, Color badge_color) {
    ui_card_item();
    ui_box((Box){.axis = DOWN, .gap = 2, .grow = true, .min_width = 120});
    ui_hbox(SPACE_2);
    ui_text(label, TYPE_BODY, WEIGHT_MEDIUM, palette->text);
    if (badge) pill(badge, badge_color, PAD(6, 1), TYPE_BADGE);
    ui_end();
    if (h.text) ui_text(h.text, TYPE_META, WEIGHT_REGULAR, h.color);
    ui_end();
}
void ui_row(const char *label, Hint h) {
    ui_row_badged(label, h, NULL, 0);
}

void ui_value_row(const char *label, Hint h, const char *value, Color color) {
    ui_row(label, h);
    ui_text(value, TYPE_NUM, WEIGHT_REGULAR, color);
    ui_end();
}
bool ui_switch_row(const char *id, const char *label, Hint h, bool on, bool disabled) {
    ui_row(label, h);
    bool toggled = ui_switch(id, on, disabled);
    ui_end();
    return toggled;
}
bool ui_flip_row(const char *id, const char *label, Hint h, bool *on, bool disabled) {
    if (!ui_switch_row(id, label, h, *on, disabled)) return false;
    *on = !*on;
    return true;
}
bool ui_button_row(const char *id, const char *label, Hint h, const char *button, ButtonKind kind,
                   bool disabled) {
    ui_row(label, h);
    bool pressed = ui_button(id, button, kind, disabled);
    ui_end();
    return pressed;
}
int ui_slider_row(const char *id, const char *label, Hint h, int value, int max,
                  const char *readout, bool disabled) {
    ui_row(label, h);
    int picked = ui_slider(id, value, max, readout, disabled);
    ui_end();
    return picked;
}
int ui_segmented_row(const char *id, const char *label, Hint h, const Option *o, size_t count,
                     const char *selected, bool disabled) {
    ui_row(label, h);
    int picked = ui_segmented(id, o, count, selected, disabled);
    ui_end();
    return picked;
}
int ui_dropdown_row(const char *id, const char *label, Hint h, const Option *o, size_t count,
                    const char *selected, bool disabled, const char *placeholder) {
    ui_row(label, h);
    int picked = ui_dropdown(id, o, count, selected, disabled, DROPDOWN_WIDTH, placeholder);
    ui_end();
    return picked;
}

// ---- buttons

// What every control that can be clicked has in common. A disabled one cannot be found by mouse or
// keyboard.
static Box clickable(const char *id, bool disabled) {
    if (disabled) return (Box){.opacity = DISABLED_OPACITY, .align = ALIGN_CENTER, .rigid = true};
    return (Box){.id = ui_id(id),
                 .cursor = CURSOR_HAND,
                 .focusable = true,
                 .align = ALIGN_CENTER,
                 .rigid = true};
}
static bool clicked(Touch t) {
    return t.clicked && input_acted();
}

typedef struct {
    Color fill, hover, text, border;
} ButtonColors;
static ButtonColors button_colors(ButtonKind kind) {
    const Palette *p = palette;
    if (kind == BUTTON_PRIMARY)
        return (ButtonColors){p->accent_soft, p->accent_hover, p->accent, p->accent};
    if (kind == BUTTON_DANGER) return (ButtonColors){p->love_soft, p->love_hover, p->love, p->love};
    return (ButtonColors){p->overlay, p->hover, p->text, p->border_control};
}

bool ui_button(const char *id, const char *label, ButtonKind kind, bool disabled) {
    ButtonColors c = button_colors(kind);
    Box b = clickable(id, disabled);
    Touch t = ui_touch(b.id);
    b.pack = PACK_CENTER;
    b.pad = PAD(SPACE_3, 6);
    b.min_height = CONTROL_HEIGHT;
    b.radius = RADIUS_SM;
    b.fill = t.hovered ? c.hover : c.fill;
    b.border = c.border;
    b.border_width = 1;
    ui_box(b);
    ui_text_line(label, TYPE_NUM, WEIGHT_MEDIUM, c.text);
    ui_end();
    return clicked(t);
}

bool ui_icon_button(const char *id, Icon icon, bool disabled) {
    Box b = clickable(id, disabled);
    Touch t = ui_touch(b.id);
    b.pack = PACK_CENTER;
    b.width = b.height = CONTROL_HEIGHT;
    b.radius = RADIUS_SM;
    b.fill = t.hovered ? palette->hover : palette->overlay;
    b.border = t.hovered ? palette->border_control : palette->border_subtle;
    b.border_width = 1;
    ui_box(b);
    ui_icon(icon, 13, palette->subtle);
    ui_end();
    return clicked(t);
}

bool ui_toolbar_button(const char *id, Icon icon, const char *label) {
    Box b = clickable(id, false);
    Touch t = ui_touch(b.id);
    b.pad = PAD(10, 0);
    b.gap = 6;
    b.min_height = CONTROL_HEIGHT;
    b.radius = RADIUS_SM;
    b.fill = t.hovered ? palette->hover : 0;
    ui_box(b);
    ui_icon(icon, 14, palette->subtle);
    ui_text_line(label, TYPE_NUM, WEIGHT_REGULAR, t.hovered ? palette->text : palette->subtle);
    ui_end();
    return clicked(t);
}

bool ui_switch(const char *id, bool on, bool disabled) {
    Box b = clickable(id, disabled);
    Touch t = ui_touch(b.id);
    b.min_height = CONTROL_HEIGHT;
    ui_box(b);
    ui_box((Box){.width = 40,
                 .height = 22,
                 .pad = PAD_ALL(3),
                 .align = ALIGN_CENTER,
                 .pack = on ? PACK_END : PACK_START,
                 .radius = RADIUS_PILL,
                 .fill = on ? palette->accent : palette->border_control});
    ui_dot(16, on ? palette->base : palette->text);
    ui_end();
    ui_end();
    return clicked(t);
}

bool ui_swatch(const char *id, Color color, bool active) {
    Box b = clickable(id, false);
    Touch t = ui_touch(b.id);
    b.width = b.height = 24;
    b.radius = RADIUS_PILL;
    b.fill = color;
    b.border = active ? palette->text : palette->surface;
    b.border_width = 2;
    ui_box(b);
    ui_end();
    return clicked(t);
}

// ---- slider

// The value below the mouse. The thumb's middle goes from half a thumb after the left end to half a
// thumb before the right one.
static int value_at_mouse(u32 id, int max, int value) {
    const Hit *h = input_find(id);
    if (!h) return value;
    float thumb = 16 * ui_scale(), x = (float)(input.mouse_x - h->at.x) - thumb / 2;
    float ratio = x / MAX((float)h->at.w - thumb, 1);
    return (int)(CLAMP(ratio, 0, 1) * (float)max + 0.5f);
}
static int slider_key(int value, int max) {
    static const struct {
        int key, step;
    } keys[] = {
        {KEY_LEFT, -1}, {KEY_DOWN, -1},       {KEY_RIGHT, 1},
        {KEY_UP, 1},    {KEY_PAGE_DOWN, -10}, {KEY_PAGE_UP, 10},
    };
    for (size_t i = 0; i < COUNT(keys); i++) {
        if (ui_key(0, keys[i].key)) return value + keys[i].step;
        if (ui_key(MOD_SHIFT, keys[i].key)) return value + 5 * keys[i].step;
    }
    if (ui_key(0, KEY_HOME)) return 0;
    if (ui_key(0, KEY_END)) return max;
    return value;
}
static int slider_input(u32 id, Touch t, int value, int max) {
    int picked = value;
    if (input.pointing && t.held)
        picked = value_at_mouse(id, max, value);
    else if (input.wheeled == id)
        picked = value + input.wheel_steps * (input.mods & MOD_SHIFT ? 5 : 1);
    else if (t.focused)
        picked = slider_key(value, max);
    return CLAMP(picked, 0, max);
}

int ui_slider(const char *id, int value, int max, const char *readout, bool disabled) {
    max = MAX(max, 1);
    value = CLAMP(value, 0, max);
    Box b = clickable(id, disabled);
    Touch t = ui_touch(b.id);
    int picked = disabled ? value : slider_input(b.id, t, value, max);
    b.grow = true;
    b.rigid = false;
    b.min_width = 160;
    b.height = CONTROL_HEIGHT;
    if (t.hovered) b.opacity = 0.95f;
    ui_box((Box){.width = 300, .gap = SPACE_3, .align = ALIGN_CENTER, .rigid = true});
    Node *n = ui_add(NODE_SLIDER, b);
    n->ratio = disabled ? 0 : (float)picked / (float)max;
    n->active = t.held;
    ui_box((Box){.width = 68, .pack = PACK_END, .rigid = true});
    ui_text_line(disabled  ? "–"
                 : readout ? readout
                           : ui_fmt("%d", picked),
                 TYPE_NUM, WEIGHT_REGULAR, palette->subtle);
    ui_end();
    ui_end();
    return picked != value && input_acted() ? picked : -1;
}

// ---- one of several

// Continues on a second line in a window too narrow for all of it.
int ui_segmented(const char *id, const Option *o, size_t count, const char *selected,
                 bool disabled) {
    int picked = -1;
    ui_box((Box){.gap = 2,
                 .pad = PAD_ALL(2),
                 .min_height = CONTROL_HEIGHT,
                 .align = ALIGN_CENTER,
                 .wrap = true,
                 .radius = RADIUS_MD,
                 .fill = palette->base,
                 .border = palette->border_control,
                 .border_width = 1,
                 .opacity = disabled ? DISABLED_OPACITY : 1});
    for (size_t i = 0; i < count; i++) {
        bool active = str_eq(selected, o[i].value);
        Box b = disabled ? (Box){.rigid = true} : clickable(ui_fmt("%s-%s", id, o[i].value), false);
        Touch t = ui_touch(b.id);
        b.pad = PAD(SPACE_3, 4);
        b.radius = RADIUS_SM;
        b.fill = active ? palette->overlay : 0;
        ui_box(b);
        ui_text_line(o[i].label, TYPE_NUM, active ? WEIGHT_MEDIUM : WEIGHT_REGULAR,
                     active || t.hovered ? palette->text : palette->subtle);
        ui_end();
        if (clicked(t)) picked = (int)i;
    }
    ui_end();
    return picked;
}

void ui_close_menu(void) {
    open_menu = 0;
}

// Moves the highlight with the arrow keys. Returns true when Enter chose what is highlighted.
static bool menu_key(int count) {
    int from = menu_cursor;
    if (ui_key(0, KEY_ESCAPE))
        ui_close_menu();
    else if (ui_key(0, KEY_ENTER) || ui_key(0, KEY_SPACE))
        return menu_cursor >= 0;
    else if (ui_key(0, KEY_DOWN))
        menu_cursor = MIN(menu_cursor + 1, count - 1);
    else if (ui_key(0, KEY_UP))
        menu_cursor = MAX(menu_cursor - 1, 0);
    else if (ui_key(0, KEY_HOME))
        menu_cursor = 0;
    else if (ui_key(0, KEY_END))
        menu_cursor = count - 1;
    input.reveal |= menu_cursor != from;
    return false;
}

static bool menu_option(u32 id, const char *label, bool active, bool last_reached) {
    Touch t = ui_touch(id);
    bool lit = input.by_keyboard ? last_reached : t.hovered;
    ui_box((Box){.id = id,
                 .cursor = CURSOR_HAND,
                 .gap = SPACE_2,
                 .pad = PAD(10, 6),
                 .align = ALIGN_CENTER,
                 .pack = PACK_BETWEEN,
                 .radius = 5,
                 .fill = lit      ? palette->hover
                         : active ? palette->accent_soft
                                  : 0});
    ui_text_line(label, TYPE_NUM, active ? WEIGHT_MEDIUM : WEIGHT_REGULAR,
                 active ? palette->accent : palette->text);
    if (active) ui_icon(ICON_CHECK, 12, palette->accent);
    ui_end();
    return clicked(t);
}

static int menu(const char *id, const Option *o, size_t count, const char *selected, float width) {
    int picked = menu_key((int)count) ? menu_cursor : -1;
    ui_box((Box){.id = ui_id(ui_fmt("%s-menu", id)),
                 .floating = FLOAT_BELOW,
                 .scroll = true,
                 .axis = DOWN,
                 .min_width = width,
                 .max_height = MENU_MAX_HEIGHT,
                 .pad = PAD_ALL(SPACE_1),
                 .radius = RADIUS_MD,
                 .fill = palette->surface,
                 .border = palette->border_control,
                 .border_width = 1,
                 .shadow = SHADOW_LARGE});
    for (size_t i = 0; i < count; i++) {
        u32 option = ui_id(ui_fmt("%s-opt-%s", id, o[i].value));
        if (!input.by_keyboard && input.hovered == option) menu_cursor = (int)i;
        if (menu_option(option, o[i].label, str_eq(selected, o[i].value), menu_cursor == (int)i))
            picked = (int)i;
        if (menu_cursor == (int)i && input.reveal) input.reveal_id = option;
    }
    ui_end();
    return picked;
}

static int find_option(const Option *o, size_t count, const char *value) {
    for (size_t i = 0; value && i < count; i++)
        if (str_eq(o[i].value, value)) return (int)i;
    return -1;
}

static void toggle_menu(u32 id, int selected) {
    open_menu = open_menu == id ? 0 : id;
    menu_cursor = selected;
    input.reveal = open_menu != 0;
}

int ui_dropdown(const char *id, const Option *o, size_t count, const char *selected, bool disabled,
                float width, const char *placeholder) {
    int current = find_option(o, count, selected), picked = -1;
    Box b = clickable(id, disabled);
    Touch t = ui_touch(b.id);
    if (t.clicked || (t.focused && open_menu != b.id && (ui_key(0, KEY_DOWN) || ui_key(0, KEY_UP))))
        toggle_menu(b.id, current);
    bool open = b.id && open_menu == b.id;
    b.pack = PACK_BETWEEN;
    b.gap = SPACE_2;
    b.pad = PAD(SPACE_3, 6);
    b.min_width = width;
    b.max_width = MAX(width, 420);
    b.min_height = CONTROL_HEIGHT;
    b.radius = RADIUS_SM;
    b.fill = t.hovered ? palette->hover : palette->overlay;
    b.border = open ? palette->accent : palette->border_control;
    b.border_width = 1;
    ui_box(b);
    const char *shown = current >= 0 ? o[current].label : placeholder ? placeholder : "Select…";
    ui_text_line(shown, TYPE_NUM, WEIGHT_REGULAR, current >= 0 ? palette->text : palette->subtle);
    ui_icon(ICON_CHEVRON, 14, palette->subtle);
    if (open) picked = menu(id, o, count, selected, width);
    ui_end();
    if (picked < 0) return -1;
    ui_close_menu();
    input_acted();
    return picked;
}
