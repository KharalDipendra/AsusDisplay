// Keys, and the text that they type. Windows sends the two separately: a key first, and then, once
// the keyboard layout, dead keys and an input method have had their say, the characters.
#include "windows_desktop.h"
#include "base/types.h"
#include <imm.h>

// ---- keys by name and by Windows' number

static const struct {
    KeyCode key;
    u8 virtual_key;
} SPECIAL_KEYS[] = {
    {KEY_SPACE, VK_SPACE},   {KEY_ENTER, VK_RETURN},   {KEY_ESCAPE, VK_ESCAPE},
    {KEY_TAB, VK_TAB},       {KEY_BACKSPACE, VK_BACK}, {KEY_DELETE, VK_DELETE},
    {KEY_INSERT, VK_INSERT}, {KEY_UP, VK_UP},          {KEY_DOWN, VK_DOWN},
    {KEY_LEFT, VK_LEFT},     {KEY_RIGHT, VK_RIGHT},    {KEY_HOME, VK_HOME},
    {KEY_END, VK_END},       {KEY_PAGE_UP, VK_PRIOR},  {KEY_PAGE_DOWN, VK_NEXT},
};
// What these keys type on an American keyboard, for layouts where they type no ASCII character.
static const struct {
    char key;
    u8 virtual_key;
} PUNCTUATION[] = {
    {';', VK_OEM_1},      {'=', VK_OEM_PLUS}, {',', VK_OEM_COMMA}, {'-', VK_OEM_MINUS},
    {'.', VK_OEM_PERIOD}, {'/', VK_OEM_2},    {'`', VK_OEM_3},     {'[', VK_OEM_4},
    {'\\', VK_OEM_5},     {']', VK_OEM_6},    {'\'', VK_OEM_7},
};

// These have the same number in both, whatever the layout: a Greek one has keys A to Z too.
static bool is_letter_or_digit(int key) {
    return (key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z');
}

// The character that the key types without Shift, 0 when it isn't one of ASCII.
static int typed_by(int virtual_key) {
    enum { WITHOUT_DEAD_KEY_MARK = 0x7FFF };
    UINT c = MapVirtualKeyW((UINT)virtual_key, MAPVK_VK_TO_CHAR) & WITHOUT_DEAD_KEY_MARK;
    return c > ' ' && c < 127 ? (int)c : 0;
}

static int virtual_to_key(int virtual_key) {
    if (is_letter_or_digit(virtual_key)) return virtual_key;
    if (virtual_key >= VK_F1 && virtual_key <= VK_F12) return KEY_F1 + virtual_key - VK_F1;
    for (size_t i = 0; i < COUNT(SPECIAL_KEYS); i++)
        if (SPECIAL_KEYS[i].virtual_key == virtual_key) return (int)SPECIAL_KEYS[i].key;
    int typed = typed_by(virtual_key);
    if (typed) return typed;
    for (size_t i = 0; i < COUNT(PUNCTUATION); i++)
        if (PUNCTUATION[i].virtual_key == virtual_key) return PUNCTUATION[i].key;
    return KEY_NONE;
}

int key_to_virtual(int key) {
    if (key == KEY_NONE) return 0;
    if (is_letter_or_digit(key)) return key;
    if (key >= KEY_F1 && key <= KEY_F12) return VK_F1 + key - KEY_F1;
    for (size_t i = 0; i < COUNT(SPECIAL_KEYS); i++)
        if ((int)SPECIAL_KEYS[i].key == key) return SPECIAL_KEYS[i].virtual_key;
    for (int v = VK_OEM_1; v <= VK_OEM_102; v++)
        if (virtual_to_key(v) == key) return v;
    return 0;
}

// ---- events

u8 mods_now(void) {
    static const struct {
        int virtual_key;
        u8 mod;
    } KEYS[] = {{VK_CONTROL, MOD_CTRL},
                {VK_MENU, MOD_ALT},
                {VK_SHIFT, MOD_SHIFT},
                {VK_LWIN, MOD_SUPER},
                {VK_RWIN, MOD_SUPER}};
    u8 mods = 0;
    for (size_t i = 0; i < COUNT(KEYS); i++)
        if (GetKeyState(KEYS[i].virtual_key) < 0) mods |= KEYS[i].mod;
    return mods;
}

static void push_key(DesktopEventKind kind, const MSG *m) {
    enum { WAS_DOWN = 1 << 30 };
    // An input method has the key, and its text follows.
    if (m->wParam == VK_PROCESSKEY || m->wParam == VK_PACKET) return;
    push_event((DesktopEvent){.kind = kind,
                              .key = {.code = virtual_to_key((int)m->wParam),
                                      .mods = mods_now(),
                                      .repeat = kind == EV_KEY_DOWN && m->lParam & WAS_DOWN}});
}

static void push_text(const wchar_t *text, int length) {
    DesktopEvent e = {.kind = EV_TEXT};
    WideCharToMultiByte(CP_UTF8, 0, text, length, e.text, sizeof e.text - 1, NULL, NULL);
    push_event(e);
}

// Characters outside the basic plane come in two halves, a message each.
static void character_typed(Window *w, wchar_t c) {
    enum { DELETE_CHARACTER = 127 };
    wchar_t high = w->high_surrogate;
    w->high_surrogate = IS_HIGH_SURROGATE(c) ? c : 0;
    if (IS_HIGH_SURROGATE(c)) return;
    if (IS_LOW_SURROGATE(c)) {
        if (high) push_text((const wchar_t[]){high, c}, 2);
        return;
    }
    bool is_key = c < ' ' || c == DELETE_CHARACTER; // Enter, Ctrl+A and the like are no text
    if (!is_key) push_text(&c, 1);
}

// The input method opens its window where text was last clicked.
static void place_input_method(const Window *w) {
    HIMC context = ImmGetContext(w->hwnd);
    if (!context) return;
    COMPOSITIONFORM place = {.dwStyle = CFS_POINT,
                             .ptCurrentPos = {w->mouse.press_x, w->mouse.press_y}};
    ImmSetCompositionWindow(context, &place);
    ImmReleaseContext(w->hwnd, context);
}

// ----------------------------------------------------------------

// The SYS messages are those with Alt held, and F10. The system still gets what it does for every
// window: Alt+F4 closes it and Alt+Space opens its menu.
bool keyboard_message(Window *w, const MSG *m) {
    switch (m->message) {
    case WM_KEYDOWN: push_key(EV_KEY_DOWN, m); return true;
    case WM_SYSKEYDOWN: push_key(EV_KEY_DOWN, m); return m->wParam != VK_F4;
    case WM_KEYUP:
    case WM_SYSKEYUP: push_key(EV_KEY_UP, m); return true;
    case WM_CHAR: character_typed(w, (wchar_t)m->wParam); return true;
    case WM_SYSCHAR: return m->wParam != ' '; // the system would beep at any other
    case WM_IME_STARTCOMPOSITION: place_input_method(w); return false;
    default: return false;
    }
}
