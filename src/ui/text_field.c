// The text field: one line, edited with the usual keys. The page owns the TextField with the text
// in it.
#include "controls.h"
#include "shell.h"
#include "ui_state.h"
#include "base/text.h"
#include "desktop/clipboard.h"
#include <string.h>

// ---- places in the text, in bytes

static bool inside_character(const char *text, int at) {
    return ((u8)text[at] & 0xc0) == 0x80;
}

static int character_start(const char *text, int at) {
    while (at > 0 && inside_character(text, at))
        at--;
    return at;
}

static int character_before(const char *text, int at) {
    return at > 0 ? character_start(text, at - 1) : 0;
}

static int character_after(const char *text, int at) {
    if (!text[at]) return at;
    do
        at++;
    while (inside_character(text, at));
    return at;
}

static int word_before(const char *text, int at) {
    while (at > 0 && is_space(text[at - 1]))
        at--;
    while (at > 0 && !is_space(text[at - 1]))
        at--;
    return at;
}

static int word_after(const char *text, int at) {
    while (text[at] && !is_space(text[at]))
        at++;
    while (is_space(text[at]))
        at++;
    return at;
}

// ---- editing

static int selection_start(const TextField *field) {
    return MIN(field->cursor, field->anchor);
}

static int selection_end(const TextField *field) {
    return MAX(field->cursor, field->anchor);
}

static bool has_selection(const TextField *field) {
    return field->cursor != field->anchor;
}

void text_field_set(TextField *field, const char *text) {
    copy_text(field->text, sizeof field->text, text);
    field->cursor = field->anchor = (int)strlen(field->text);
    field->scroll = 0;
}

static void erase(TextField *field, int from, int to) {
    memmove(field->text + from, field->text + to, strlen(field->text + to) + 1);
    field->cursor = field->anchor = from;
}

static void erase_selection(TextField *field) {
    if (has_selection(field)) erase(field, selection_start(field), selection_end(field));
}

// Replaces the selection by the first line of `text`, as far as it fits, without control
// characters.
static void insert(TextField *field, const char *text) {
    erase_selection(field);
    size_t room = sizeof field->text - 1 - strlen(field->text), count = 0;
    char add[sizeof field->text];
    while (*text && *text != '\n' && *text != '\r') {
        size_t length = (size_t)character_after(text, 0);
        bool is_control = (u8)*text < 0x20 || *text == 0x7f;
        if (!is_control) {
            if (count + length > room) break;
            memcpy(add + count, text, length);
            count += length;
        }
        text += length;
    }
    char *at = field->text + field->cursor;
    memmove(at + count, at, strlen(at) + 1);
    memcpy(at, add, count);
    field->cursor += (int)count;
    field->anchor = field->cursor;
}

static void copy_selection(Ui *ui, const TextField *field) {
    if (!has_selection(field)) return;
    int start = selection_start(field), length = selection_end(field) - start;
    clipboard_set(str_dupn(ui_arena(ui), field->text + start, (size_t)length));
}

// ---- keys

// Where a key takes the cursor, or -1 for keys that do not move it.
static int moved_to(const TextField *field, int key, bool by_word, bool select) {
    const char *text = field->text;
    int cursor = field->cursor;
    bool leave_selection = has_selection(field) && !select;
    switch (key) {
    case KEY_LEFT:
        if (leave_selection) return selection_start(field);
        return by_word ? word_before(text, cursor) : character_before(text, cursor);
    case KEY_RIGHT:
        if (leave_selection) return selection_end(field);
        return by_word ? word_after(text, cursor) : character_after(text, cursor);
    case KEY_HOME: return 0;
    case KEY_END: return (int)strlen(text);
    default: return -1;
    }
}

static bool delete_with_key(TextField *field, int key, bool by_word) {
    if (key != KEY_BACKSPACE && key != KEY_DELETE) return false;
    const char *text = field->text;
    int cursor = field->cursor;
    if (has_selection(field))
        erase_selection(field);
    else if (key == KEY_BACKSPACE)
        erase(field, by_word ? word_before(text, cursor) : character_before(text, cursor), cursor);
    else
        erase(field, cursor, by_word ? word_after(text, cursor) : character_after(text, cursor));
    return true;
}

// Together with Ctrl.
static bool clipboard_key(Ui *ui, TextField *field, int key) {
    switch (key) {
    case 'A':
        field->anchor = 0;
        field->cursor = (int)strlen(field->text);
        return true;
    case 'C': copy_selection(ui, field); return true;
    case 'X':
        copy_selection(ui, field);
        erase_selection(field);
        return true;
    case 'V': {
        const char *text = clipboard_get(ui_arena(ui));
        if (text) insert(field, text);
        return true;
    }
    default: return false;
    }
}

// Returns whether the field had a use for the key.
static bool edit_with_key(Ui *ui, TextField *field, int key, u8 mods) {
    bool ctrl = mods & MOD_CTRL, shift = mods & MOD_SHIFT;
    if (!key || mods & (MOD_ALT | MOD_SUPER)) return false;
    int target = moved_to(field, key, ctrl, shift);
    if (target >= 0) {
        field->cursor = target;
        if (!shift) field->anchor = target;
        return true;
    }
    if (delete_with_key(field, key, ctrl)) return true;
    return ctrl && !shift && clipboard_key(ui, field, key);
}

// Keys and typed text. Returns whether Enter was pressed.
static bool answer_to_keys(Ui *ui, TextField *field) {
    FrameInput *now = &ui->input.now;
    if (now->typed[0]) insert(field, now->typed);
    if (ui_key(ui, 0, KEY_ENTER)) return true;
    if (ui_key(ui, 0, KEY_ESCAPE)) {
        field->anchor = field->cursor;
        input_focus(&ui->input, 0);
    } else if (edit_with_key(ui, field, now->key, now->mods)) {
        now->key = 0;
    }
    return false;
}

// ---- the mouse

static void select_word(TextField *field, int at) {
    const char *text = field->text;
    bool in_word = text[at] && !is_space(text[at]);
    field->anchor = word_before(text, in_word ? character_after(text, at) : at);
    field->cursor = at;
    while (text[field->cursor] && !is_space(text[field->cursor]))
        field->cursor++;
}

// A click sets the cursor, dragging selects, two clicks select a word and three everything. `left`:
// where the visible part of the text begins.
static void answer_to_mouse(Ui *ui, TextField *field, Touch touch, const TextLine *line,
                            float left) {
    const Input *input = &ui->input;
    if (!touch.held || !input->now.pointing) return;
    int at = (int)text_byte_at(line, (float)input->mouse_x - left + field->scroll);
    if (input->clicks == 2) { // moving a little after that keeps the word
        if (touch.pressed) select_word(field, at);
    } else if (touch.pressed && input->clicks > 2) {
        field->anchor = 0;
        field->cursor = (int)strlen(field->text);
    } else {
        field->cursor = at;
        if (touch.pressed) field->anchor = at;
    }
}

// ---- the widget

static const TextLine *shape_field(Ui *ui, const char *text) {
    return text_shape(ui->text, text, WEIGHT_REGULAR, TYPE_NUM * ui->scale);
}

// The page may have changed the text since the last frame.
static void check_field(TextField *field) {
    field->text[sizeof field->text - 1] = 0;
    int length = (int)strlen(field->text);
    field->cursor = character_start(field->text, CLAMP(field->cursor, 0, length));
    field->anchor = character_start(field->text, CLAMP(field->anchor, 0, length));
}

static void keep_cursor_visible(TextField *field, const TextLine *line, float width, float scale) {
    float caret = text_caret_x(line, (u32)field->cursor), room = 2 * scale;
    if (caret - field->scroll > width - room) field->scroll = caret - width + room;
    if (caret < field->scroll) field->scroll = caret;
    field->scroll = CLAMP(field->scroll, 0, MAX(line->width + room - width, 0));
}

static FieldNode describe_field(Ui *ui, const TextField *field, const char *placeholder,
                                bool focused) {
    const TextLine *line = shape_field(ui, field->text);
    bool empty = !field->text[0];
    FieldNode node = {
        .line = line,
        .line_height = text_line_height(TYPE_NUM, ui->scale),
        .color = empty ? ui->palette->muted : ui->palette->text,
        .focused = focused,
        .scroll = empty ? 0 : field->scroll,
        .caret = text_caret_x(line, (u32)field->cursor),
    };
    if (empty && !focused && placeholder) node.line = shape_field(ui, placeholder);
    if (focused) {
        node.select_from = text_caret_x(line, (u32)selection_start(field));
        node.select_to = text_caret_x(line, (u32)selection_end(field));
    }
    return node;
}

bool ui_text_field(Ui *ui, const char *id, TextField *field, const char *placeholder,
                   bool disabled) {
    const Palette *palette = ui->palette;
    u32 field_id = disabled ? 0 : ui_id(ui, id);
    Touch touch = ui_touch(ui, field_id);
    const Hit *last = hits_find(&ui->hits, field_id); // where it is in the last picture
    float inset = (float)(to_pixels(10, ui->scale) + 1);
    check_field(field);
    if (last) {
        const TextLine *line = shape_field(ui, field->text);
        answer_to_mouse(ui, field, touch, line, (float)last->at.x + inset);
    }
    bool entered = touch.focused && answer_to_keys(ui, field);
    bool focused = touch.focused && ui->input.focus == field_id; // Escape gives it away
    if (last && focused) {
        const TextLine *line = shape_field(ui, field->text);
        keep_cursor_visible(field, line, (float)last->at.w - 2 * inset, ui->scale);
    }

    Box box = {
        .id = field_id,
        .cursor = disabled ? CURSOR_ARROW : CURSOR_TEXT,
        .focusable = !disabled,
        .grow = true,
        .min_width = 160,
        .min_height = CONTROL_HEIGHT,
        .pad = PAD(10, 6),
        .radius = RADIUS_SM,
        .fill = palette->base,
        .center = true,
        .border = focused ? palette->accent : palette->border_control,
        .border_width = 1,
        .opacity = disabled ? DISABLED_OPACITY : 1,
    };
    FieldNode node = describe_field(ui, field, placeholder, focused);
    ui_add(ui, NODE_FIELD, box)->field = node;
    return entered;
}
