// The parts that make up the window: title bar, sidebar, page, footer, messages and dialogs.
#include "core.h"
#include "base/text.h"

#define PAGE_WIDTH 860.0f
#define CLOSE_RED 0xffc42b1cu

WindowFrame window_frame;

// ---- title bar

// The free parts of the bar move the window. A small movement first, so that a click or double
// click does not.
static void move_window(Touch t) {
    if (t.pressed && input.clicks >= 2) {
        ui_ask(ASK_MAXIMIZE, EDGE_NONE);
        input.active = 0;
        return;
    }
    int dx = input.mouse_x - input.start_x, dy = input.mouse_y - input.start_y;
    if (!t.held || !input.pointing || dx * dx + dy * dy < 9) return;
    ui_ask(ASK_MOVE, EDGE_NONE);
    input.active = 0; // the system has the mouse from here on
}

static void resize_window(void) {
    u32 edge = input.pressed - EDGE_ID;
    if (edge < EDGE_TOP || edge > EDGE_BOTTOM_RIGHT) return;
    ui_ask(ASK_RESIZE, (Edge)edge);
    input.active = 0;
}

void ui_title_bar(const char *title, bool maximized) {
    u32 id = ui_id("title-bar");
    window_frame = (WindowFrame){.drawn = true, .maximized = maximized};
    move_window(ui_touch(id));
    resize_window();
    ui_box((Box){.id = id,
                 .height = 40,
                 .align = ALIGN_CENTER,
                 .fill = palette->surface,
                 .line = {.bottom = 1},
                 .border = palette->border_subtle});
    ui_box((Box){.gap = SPACE_2, .pad = {14, 0, SPACE_4, 0}, .align = ALIGN_CENTER, .rigid = true});
    ui_icon(ICON_LOGO, 18, palette->accent);
    ui_text_line(title, TYPE_NUM, WEIGHT_SEMIBOLD, palette->text);
    ui_end();
    ui_hbox(SPACE_1);
}

bool ui_monitor_tab(const char *id, const char *name, const char *note, Color dot, bool active) {
    u32 tab = ui_id(id);
    Touch t = ui_touch(tab);
    ui_box((Box){.id = tab,
                 .cursor = CURSOR_HAND,
                 .focusable = true,
                 .height = 28,
                 .gap = SPACE_2,
                 .pad = PAD(10, 0),
                 .align = ALIGN_CENTER,
                 .radius = RADIUS_SM,
                 .fill = t.hovered ? palette->hover
                         : active  ? palette->overlay
                                   : 0});
    ui_dot(7, dot);
    Weight weight = active ? WEIGHT_MEDIUM : WEIGHT_REGULAR;
    ui_text_line(name, TYPE_NUM, weight, active || t.hovered ? palette->text : palette->subtle);
    if (!str_empty(note)) ui_text_line(note, TYPE_SECTION, weight, palette->muted);
    ui_end();
    return t.clicked && input_acted();
}

static void window_button(const char *id, Icon icon, WindowAsk what) {
    u32 button = ui_id(id);
    Touch t = ui_touch(button);
    bool close = what == ASK_CLOSE;
    ui_box((Box){.id = button,
                 .width = 46,
                 .align = ALIGN_CENTER,
                 .pack = PACK_CENTER,
                 .rigid = true,
                 .fill = !t.hovered ? 0
                         : close    ? CLOSE_RED
                                    : palette->hover});
    ui_icon(icon, 14, !t.hovered ? palette->subtle : close ? 0xffffffffu : palette->text);
    ui_end();
    if (t.clicked) ui_ask(what, EDGE_NONE);
}

void ui_title_bar_right(void) {
    ui_end(); // the tabs
    ui_add(NODE_BOX, (Box){.grow = true});
    Node *tools = ui_open(
        (Box){.gap = SPACE_1, .pad = {0, 0, 6, 0}, .align = ALIGN_CENTER, .rigid = true});
    tools->closes_parent = true;
    Node *bar = tools->parent;
    ui_reopen(bar);
    ui_box((Box){.height = 39, .rigid = true});
    window_button("win-min", ICON_MINIMIZE, ASK_MINIMIZE);
    window_button("win-max", window_frame.maximized ? ICON_RESTORE : ICON_MAXIMIZE, ASK_MAXIMIZE);
    window_button("win-close", ICON_CLOSE, ASK_CLOSE);
    ui_reopen(tools); // the toolbar buttons that follow stand left of these
}

Rect ui_maximize_button(void) {
    const Hit *h = input_find(ui_id("win-max"));
    return h ? h->at : (Rect){0, 0, 0, 0};
}

// ---- sidebar, page and footer

void ui_window_body(void) {
    ui_box((Box){.grow = true});
}

void ui_sidebar(void) {
    ui_box((Box){.id = ui_id("sidebar"),
                 .scroll = true,
                 .axis = DOWN,
                 .width = 208,
                 .gap = 2,
                 .pad = PAD_ALL(10),
                 .rigid = true,
                 .fill = palette->surface,
                 .line = {.right = 1},
                 .border = palette->border_subtle});
}
void ui_sidebar_heading(const char *title, const char *name) {
    ui_box((Box){.axis = DOWN, .gap = 2, .pad = {.bottom = SPACE_1}});
    ui_section_header(title);
    if (!str_empty(name)) {
        ui_box((Box){.pad = PAD(SPACE_1, 0)});
        ui_text_line(name, TYPE_META, WEIGHT_MEDIUM, palette->subtle);
        ui_end();
    }
    ui_end();
}
bool ui_nav_item(const char *id, Icon icon, const char *label, bool active) {
    u32 item = ui_id(id);
    Touch t = ui_touch(item);
    ui_box((Box){.id = item,
                 .cursor = CURSOR_HAND,
                 .focusable = true,
                 .height = 36,
                 .gap = 10,
                 .pad = {SPACE_3, 0, 10, 0},
                 .align = ALIGN_CENTER,
                 .radius = RADIUS_SM,
                 .fill = t.hovered ? palette->hover
                         : active  ? palette->overlay
                                   : 0});
    ui_icon(icon, 16, active ? palette->accent : palette->muted);
    ui_text_line(label, TYPE_BODY, active ? WEIGHT_MEDIUM : WEIGHT_REGULAR,
                 active || t.hovered ? palette->text : palette->subtle);
    ui_end();
    return t.clicked && input_acted();
}
void ui_sidebar_line(void) {
    ui_box((Box){.axis = DOWN, .pad = PAD(0, SPACE_2)});
    ui_add(NODE_BOX, (Box){.height = 1, .fill = palette->border_subtle});
    ui_end();
}

void ui_content(void) {
    ui_box((Box){.axis = DOWN, .grow = true});
}

void ui_page(const char *id, const char *title) {
    ui_box((Box){.id = ui_id(ui_fmt("page-%s", id)), .scroll = true, .axis = DOWN, .grow = true});
    Node *column = ui_open((Box){.axis = DOWN,
                                 .gap = SPACE_6,
                                 .pad = PAD(SPACE_8, SPACE_6),
                                 .max_width = PAGE_WIDTH,
                                 .center = true});
    column->closes_parent = true;
    if (!str_empty(title)) ui_text(title, TYPE_TITLE, WEIGHT_SEMIBOLD, palette->text);
}

void ui_footer(void) {
    ui_box((Box){.axis = DOWN,
                 .height = FOOTER_HEIGHT,
                 .pack = PACK_CENTER,
                 .fill = palette->base,
                 .line = {.top = 1},
                 .border = palette->border_subtle});
    ui_open((Box){.axis = DOWN, .pad = PAD(SPACE_8, 0), .max_width = PAGE_WIDTH, .center = true})
        ->closes_parent = true;
}

void ui_banner(Color dot, Color border, const char *title, const char *text) {
    ui_box((Box){.gap = SPACE_4,
                 .pad = PAD(SPACE_4, SPACE_3),
                 .align = ALIGN_CENTER,
                 .radius = RADIUS_LG,
                 .fill = palette->surface,
                 .border = border,
                 .border_width = 1});
    ui_box((Box){.gap = 10, .align = ALIGN_CENTER, .grow = true, .min_width = 140});
    ui_dot(8, dot);
    ui_box((Box){.axis = DOWN, .gap = 2, .grow = true});
    ui_text(title, TYPE_BODY, WEIGHT_SEMIBOLD, palette->text);
    ui_text(text, TYPE_META, WEIGHT_REGULAR, palette->subtle);
    ui_end();
    ui_end();
    ui_open((Box){.gap = 6, .align = ALIGN_CENTER, .rigid = true})->closes_parent = true;
}

void ui_message(const char *title, const char *text) {
    ui_box((Box){.axis = DOWN,
                 .gap = 6,
                 .pad = PAD_ALL(SPACE_6),
                 .radius = RADIUS_LG,
                 .fill = palette->surface,
                 .border = palette->border_subtle,
                 .border_width = 1});
    ui_text(title, TYPE_MESSAGE, WEIGHT_MEDIUM, palette->text);
    ui_text(text, TYPE_NUM, WEIGHT_REGULAR, palette->subtle);
}
bool ui_message_button(const char *id, const char *label) {
    ui_box((Box){.axis = DOWN, .pad = {.top = SPACE_2}});
    bool pressed = ui_button(id, label, BUTTON_PRIMARY, false);
    ui_end();
    return pressed;
}

// ---- above everything else

bool ui_toast(const char *id, const char *text, bool error, const char *action, float lift) {
    ui_box((Box){.floating = FLOAT_BOTTOM_RIGHT, .pad = {.bottom = lift}});
    ui_box((Box){.id = ui_id(id),
                 .gap = 10,
                 .pad = PAD(14, 10),
                 .max_width = 460,
                 .align = ALIGN_CENTER,
                 .radius = RADIUS_MD,
                 .fill = palette->overlay,
                 .border = error ? palette->love : palette->border_control,
                 .border_width = 1,
                 .shadow = SHADOW_LARGE});
    ui_dot(8, error ? palette->love : palette->foam);
    ui_text(text, TYPE_NUM, WEIGHT_REGULAR, palette->text);
    bool pressed = action && ui_button(ui_fmt("%s-action", id), action, BUTTON_PRIMARY, false);
    ui_end();
    ui_end();
    return pressed;
}

bool ui_dialog(const char *id, float width, const char *title, const char *text) {
    u32 backdrop = ui_id(id);
    bool dismissed = ui_touch(backdrop).pressed || ui_key(0, KEY_ESCAPE);
    ui_box((Box){.id = backdrop,
                 .floating = FLOAT_COVER,
                 .fill = palette->backdrop,
                 .align = ALIGN_CENTER,
                 .pack = PACK_CENTER});
    Node *panel = ui_open((Box){.id = ui_id(ui_fmt("%s-panel", id)),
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
    ui_text(title, TYPE_DIALOG, WEIGHT_SEMIBOLD, palette->text);
    if (text) ui_text(text, TYPE_NUM, WEIGHT_REGULAR, palette->subtle);
    return dismissed && input_acted();
}
void ui_dialog_buttons(void) {
    ui_box((Box){.gap = SPACE_2,
                 .pad = {.top = SPACE_2},
                 .align = ALIGN_CENTER,
                 .pack = PACK_END,
                 .wrap = true});
}
