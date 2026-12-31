// The text field: one line, edited with the usual keys. The page owns the TextField with the text
// in it.
#include "core.h"
#include "base/text.h"
#include <string.h>

// ---- places in the text

static bool inside_character(const char *s, int at) {
    return ((u8)s[at] & 0xc0) == 0x80;
}
static int character_start(const char *s, int at) {
    while (at > 0 && inside_character(s, at))
        at--;
    return at;
}
static int before(const char *s, int at) {
    return at > 0 ? character_start(s, at - 1) : 0;
}
static int after(const char *s, int at) {
    if (!s[at]) return at;
    do
        at++;
    while (inside_character(s, at));
    return at;
}
static int word_before(const char *s, int at) {
    while (at > 0 && is_space(s[at - 1]))
        at--;
    while (at > 0 && !is_space(s[at - 1]))
        at--;
    return at;
}
static int word_after(const char *s, int at) {
    while (s[at] && !is_space(s[at]))
        at++;
    while (is_space(s[at]))
        at++;
    return at;
}

// ---- editing

static int selection_start(const TextField *f) {
    return MIN(f->cursor, f->anchor);
}
static int selection_end(const TextField *f) {
    return MAX(f->cursor, f->anchor);
}
static bool has_selection(const TextField *f) {
    return f->cursor != f->anchor;
}

void text_field_set(TextField *f, const char *text) {
    copy_text(f->text, sizeof f->text, text);
    f->cursor = f->anchor = (int)strlen(f->text);
    f->scroll = 0;
}

static void erase(TextField *f, int from, int to) {
    memmove(f->text + from, f->text + to, strlen(f->text + to) + 1);
    f->cursor = f->anchor = from;
}

// Replaces the selection by the first line of `s`, as far as it fits, without control characters.
static void insert(TextField *f, const char *s) {
    if (has_selection(f)) erase(f, selection_start(f), selection_end(f));
    size_t room = sizeof f->text - 1 - strlen(f->text);
    char add[sizeof f->text];
    size_t n = 0;
    while (*s && *s != '\n' && *s != '\r') {
        size_t length = (size_t)after(s, 0);
        bool control = (u8)*s < 0x20 || *s == 0x7f;
        if (!control && n + length > room) break;
        if (!control) memcpy(add + n, s, length);
        n += control ? 0 : length;
        s += length;
    }
    memmove(f->text + f->cursor + n, f->text + f->cursor, strlen(f->text + f->cursor) + 1);
    memcpy(f->text + f->cursor, add, n);
    f->cursor = f->anchor = f->cursor + (int)n;
}

static void copy_selection(const TextField *f) {
    if (!has_selection(f)) return;
    clipboard_set(str_dupn(ui_arena(), f->text + selection_start(f),
                           (size_t)(selection_end(f) - selection_start(f))));
}

// Where a key takes the caret, or -1 for keys that do not move it.
static int moved_to(const TextField *f, int key, bool by_word, bool select) {
    const char *s = f->text;
    switch (key) {
    case KEY_LEFT:
        if (has_selection(f) && !select) return selection_start(f);
        return by_word ? word_before(s, f->cursor) : before(s, f->cursor);
    case KEY_RIGHT:
        if (has_selection(f) && !select) return selection_end(f);
        return by_word ? word_after(s, f->cursor) : after(s, f->cursor);
    case KEY_HOME: return 0;
    case KEY_END: return (int)strlen(s);
    default: return -1;
    }
}

static bool delete_key(TextField *f, int key, bool by_word) {
    if (key != KEY_BACKSPACE && key != KEY_DELETE) return false;
    const char *s = f->text;
    if (has_selection(f))
        erase(f, selection_start(f), selection_end(f));
    else if (key == KEY_BACKSPACE)
        erase(f, by_word ? word_before(s, f->cursor) : before(s, f->cursor), f->cursor);
    else
        erase(f, f->cursor, by_word ? word_after(s, f->cursor) : after(s, f->cursor));
    return true;
}

static bool clipboard_key(TextField *f, int key) {
    switch (key) {
    case 'A':
        f->anchor = 0;
        f->cursor = (int)strlen(f->text);
        return true;
    case 'C': copy_selection(f); return true;
    case 'X':
        copy_selection(f);
        if (has_selection(f)) erase(f, selection_start(f), selection_end(f));
        return true;
    case 'V': {
        const char *text = clipboard_get(ui_arena());
        if (text) insert(f, text);
        return true;
    }
    default: return false;
    }
}

// Returns whether the field had a use for the key.
static bool edit_key(TextField *f, int key, u8 mods) {
    bool ctrl = mods & MOD_CTRL, shift = mods & MOD_SHIFT;
    if (!key || mods & (MOD_ALT | MOD_SUPER)) return false;
    int target = moved_to(f, key, ctrl, shift);
    if (target >= 0) {
        f->cursor = target;
        if (!shift) f->anchor = target;
        return true;
    }
    return delete_key(f, key, ctrl) || (ctrl && !shift && clipboard_key(f, key));
}

// ---- the mouse

static void select_word(TextField *f, int at) {
    f->anchor = word_before(f->text,
                            f->text[at] && !is_space(f->text[at]) ? after(f->text, at) : at);
    f->cursor = at;
    while (f->text[f->cursor] && !is_space(f->text[f->cursor]))
        f->cursor++;
}

static void edit_with_mouse(TextField *f, Touch t, const TextLine *line, float left) {
    if (!t.held || !input.pointing) return;
    int at = (int)text_byte_at(line, (float)input.mouse_x - left + f->scroll);
    if (t.pressed && input.clicks == 2) {
        select_word(f, at);
        return;
    }
    if (t.pressed && input.clicks > 2) {
        f->anchor = 0;
        at = (int)strlen(f->text);
    }
    if (input.clicks == 2) return; // moving a little during a double click keeps the word
    f->cursor = at;
    if (t.pressed && input.clicks < 2) f->anchor = at;
}

// ---- the widget

static const TextLine *shaped(const char *s) {
    return text_shape(s, WEIGHT_REGULAR, TYPE_NUM * ui_scale());
}

// The page may have changed the text since the last frame.
static void check_field(TextField *f) {
    f->text[sizeof f->text - 1] = 0;
    int length = (int)strlen(f->text);
    f->cursor = character_start(f->text, CLAMP(f->cursor, 0, length));
    f->anchor = character_start(f->text, CLAMP(f->anchor, 0, length));
}

static void keep_caret_visible(TextField *f, const TextLine *line, float width) {
    float caret = text_caret_x(line, (u32)f->cursor), room = 2 * ui_scale();
    if (caret - f->scroll > width - room) f->scroll = caret - width + room;
    if (caret < f->scroll) f->scroll = caret;
    f->scroll = CLAMP(f->scroll, 0, MAX(line->width + room - width, 0));
}

// Keys and typed text. Returns whether Enter was pressed.
static bool edit_with_keys(TextField *f) {
    if (input.typed[0]) insert(f, input.typed);
    if (ui_key(0, KEY_ENTER)) return true;
    if (ui_key(0, KEY_ESCAPE)) {
        f->anchor = f->cursor;
        input_focus(0);
    } else if (edit_key(f, input.key, input.mods)) {
        input.key = 0;
    }
    return false;
}

bool ui_text_field(const char *id, TextField *f, const char *placeholder, bool disabled) {
    u32 field = disabled ? 0 : ui_id(id);
    Touch t = ui_touch(field);
    const Hit *last = input_find(field);
    float inset = (float)(ui_px(10) + 1);
    check_field(f);
    if (last) edit_with_mouse(f, t, shaped(f->text), (float)last->at.x + inset);
    bool entered = t.focused && edit_with_keys(f);
    bool focused = t.focused && input.focus == field, empty = !f->text[0];
    const TextLine *line = shaped(f->text);
    if (last && focused) keep_caret_visible(f, line, (float)last->at.w - 2 * inset);

    Node *n = ui_add(NODE_FIELD, (Box){
                                     .id = field,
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
                                 });
    n->line_height = text_height(TYPE_NUM, ui_scale());
    n->text = empty && !focused && placeholder ? shaped(placeholder) : line;
    n->color = empty ? palette->muted : palette->text;
    n->active = focused;
    n->scroll = empty ? 0 : f->scroll;
    n->caret = text_caret_x(line, (u32)f->cursor);
    n->select_from = focused ? text_caret_x(line, (u32)selection_start(f)) : 0;
    n->select_to = focused ? text_caret_x(line, (u32)selection_end(f)) : 0;
    return entered;
}
