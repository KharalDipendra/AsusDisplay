#include "keys.h"
#include "text.h"

static const struct {
    KeyCode key;
    // `other` is what a browser or Windows calls it, where that differs.
    const char *name, *other;
} NAMED[] = {
    {KEY_ENTER, "Enter", "Return"},
    {KEY_ESCAPE, "Escape", NULL},
    {KEY_TAB, "Tab", NULL},
    {KEY_BACKSPACE, "Backspace", "Back"},
    {KEY_DELETE, "Delete", NULL},
    {KEY_INSERT, "Insert", NULL},
    {KEY_UP, "Up", "ArrowUp"},
    {KEY_DOWN, "Down", "ArrowDown"},
    {KEY_LEFT, "Left", "ArrowLeft"},
    {KEY_RIGHT, "Right", "ArrowRight"},
    {KEY_HOME, "Home", NULL},
    {KEY_END, "End", NULL},
    {KEY_PAGE_UP, "PageUp", "Prior"},
    {KEY_PAGE_DOWN, "PageDown", "Next"},
    {KEY_F1, "F1", NULL},
    {KEY_F2, "F2", NULL},
    {KEY_F3, "F3", NULL},
    {KEY_F4, "F4", NULL},
    {KEY_F5, "F5", NULL},
    {KEY_F6, "F6", NULL},
    {KEY_F7, "F7", NULL},
    {KEY_F8, "F8", NULL},
    {KEY_F9, "F9", NULL},
    {KEY_F10, "F10", NULL},
    {KEY_F11, "F11", NULL},
    {KEY_F12, "F12", NULL},
    {KEY_SPACE, "Space", NULL},
};

static const char DIGITS[][2] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
static const char LETTERS[][2] = {"A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
                                  "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};

static bool is_letter(int c) {
    return c >= 'A' && c <= 'Z';
}

const char *key_name(int key) {
    if (is_digit(key)) return DIGITS[key - '0'];
    if (is_letter(key)) return LETTERS[key - 'A'];
    for (size_t i = 0; i < COUNT(NAMED); i++)
        if ((int)NAMED[i].key == key) return NAMED[i].name;
    return NULL;
}

KeyCode key_by_name(const char *name) {
    while (is_space((u8)*name))
        name++;
    int first = to_upper((u8)*name);
    if ((is_digit(first) || is_letter(first)) && is_blank(name + 1)) return (KeyCode)first;
    for (size_t i = 0; i < COUNT(NAMED); i++) {
        if (first != NAMED[i].name[0] && (!NAMED[i].other || first != NAMED[i].other[0])) continue;
        if (str_is(name, NAMED[i].name) || (NAMED[i].other && str_is(name, NAMED[i].other)))
            return NAMED[i].key;
    }
    return KEY_NONE;
}
