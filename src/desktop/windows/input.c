// Keys and the mouse.
#include "windows_desktop.h"
#include "base/types.h"
#include <imm.h>

static struct {
    int x, y; // where the mouse was last, and where a button last went down
    int press_x, press_y;
    bool inside;  // the window has the mouse, and EV_MOUSE_LEAVE is still to come
    wchar_t high; // the first half of a character outside the basic plane
} input;

static u8 mods_now(void) {
    static const struct {
        int key;
        u8 mod;
    } keys[] = {{VK_CONTROL, MOD_CTRL},
                {VK_MENU, MOD_ALT},
                {VK_SHIFT, MOD_SHIFT},
                {VK_LWIN, MOD_SUPER},
                {VK_RWIN, MOD_SUPER}};
    u8 mods = 0;
    for (size_t i = 0; i < COUNT(keys); i++)
        if (GetKeyState(keys[i].key) < 0) mods |= keys[i].mod;
    return mods;
}

// ---- keys

static const struct {
    u16 key;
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
static bool is_letter_or_digit(int c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z');
}

static int virtual_to_key(int virtual_key) {
    if (is_letter_or_digit(virtual_key))
        return virtual_key; // Windows gives every layout, also a Greek one, keys A to Z
    if (virtual_key >= VK_F1 && virtual_key <= VK_F12) return KEY_F1 + virtual_key - VK_F1;
    for (size_t i = 0; i < COUNT(SPECIAL_KEYS); i++)
        if (SPECIAL_KEYS[i].virtual_key == virtual_key) return SPECIAL_KEYS[i].key;
    UINT typed = MapVirtualKeyW((UINT)virtual_key, MAPVK_VK_TO_CHAR)
                 & 0x7FFF; // the top bit marks a dead key
    if (typed > ' ' && typed < 127) return (int)typed;
    for (size_t i = 0; i < COUNT(PUNCTUATION); i++)
        if (PUNCTUATION[i].virtual_key == virtual_key) return PUNCTUATION[i].key;
    return KEY_NONE;
}

int key_to_virtual(int key) {
    if (is_letter_or_digit(key)) return key;
    if (key >= KEY_F1 && key <= KEY_F12) return VK_F1 + key - KEY_F1;
    for (size_t i = 0; i < COUNT(SPECIAL_KEYS); i++)
        if (SPECIAL_KEYS[i].key == key) return SPECIAL_KEYS[i].virtual_key;
    for (int v = VK_OEM_1; v <= VK_OEM_102; v++)
        if (key && virtual_to_key(v) == key) return v;
    return 0;
}

static void key_event(EventKind kind, WPARAM virtual_key, LPARAM l) {
    enum { WAS_DOWN = 1 << 30 };
    if (virtual_key == VK_PROCESSKEY || virtual_key == VK_PACKET)
        return; // an input method has it; the text follows
    push_event((Event){.kind = kind,
                       .key = virtual_to_key((int)virtual_key),
                       .mods = mods_now(),
                       .repeat = kind == EV_KEY_DOWN && l & WAS_DOWN});
}

static void typed(wchar_t c) {
    if (IS_HIGH_SURROGATE(c)) {
        input.high = c;
        return;
    }
    wchar_t text[2] = {input.high, c};
    bool pair = IS_LOW_SURROGATE(c) && input.high;
    input.high = 0;
    if (c < ' ' || c == 127 || (IS_LOW_SURROGATE(c) && !pair))
        return; // Enter, Ctrl+A and the like are keys, not text
    Event e = {.kind = EV_TEXT};
    WideCharToMultiByte(CP_UTF8, 0, pair ? text : text + 1, pair ? 2 : 1, e.text, sizeof e.text - 1,
                        NULL, NULL);
    push_event(e);
}

// The input method opens its window where text was last clicked.
static void place_input_method(HWND hwnd) {
    HIMC context = ImmGetContext(hwnd);
    if (!context) return;
    ImmSetCompositionWindow(
        context,
        &(COMPOSITIONFORM){.dwStyle = CFS_POINT, .ptCurrentPos = {input.press_x, input.press_y}});
    ImmReleaseContext(hwnd, context);
}

// ---- mouse

static void push_mouse(EventKind kind, int button, int clicks) {
    push_event((Event){.kind = kind,
                       .x = input.x,
                       .y = input.y,
                       .button = button,
                       .clicks = clicks,
                       .mods = mods_now()});
}

static void mouse_moved(HWND hwnd, int x, int y, DWORD area) {
    if (input.inside && x == input.x && y == input.y) return; // the system repeats itself
    if (!input.inside)
        TrackMouseEvent(&(TRACKMOUSEEVENT){
            .cbSize = sizeof(TRACKMOUSEEVENT), .dwFlags = TME_LEAVE | area, .hwndTrack = hwnd});
    input.inside = true;
    input.x = x;
    input.y = y;
    push_mouse(EV_MOUSE_MOVE, 0, 0);
}

static void button_down(HWND hwnd, LPARAM at, int button, int clicks) {
    SetCapture(hwnd); // so that we also hear of it when it goes up elsewhere
    input.press_x = input.x = GET_X_LPARAM(at);
    input.press_y = input.y = GET_Y_LPARAM(at);
    push_mouse(EV_MOUSE_DOWN, button, clicks);
}
static void button_up(LPARAM at, int button, WPARAM still_down) {
    input.x = GET_X_LPARAM(at);
    input.y = GET_Y_LPARAM(at);
    if (!(still_down & (MK_LBUTTON | MK_MBUTTON | MK_RBUTTON | MK_XBUTTON1 | MK_XBUTTON2)))
        ReleaseCapture();
    push_mouse(EV_MOUSE_UP, button, 0);
}

static void wheel(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    UINT lines = 3,
         setting = message == WM_MOUSEWHEEL ? SPI_GETWHEELSCROLLLINES : SPI_GETWHEELSCROLLCHARS;
    SystemParametersInfoW(setting, 0, &lines, 0);
    if (lines == WHEEL_PAGESCROLL) lines = 10; // "one screen at a time"
    float turned = (float)GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * (float)lines;
    POINT at = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    ScreenToClient(hwnd, &at);
    Event e = {.kind = EV_WHEEL, .x = at.x, .y = at.y, .mods = mods_now()};
    if (message == WM_MOUSEWHEEL)
        e.dy = turned;
    else
        e.dx = turned;
    if (turned != 0) push_event(e);
}

// The app's own maximise button counts as part of the frame, or Windows 11 would not show its snap
// layouts there. For the app the mouse is over the window like anywhere else.
static bool frame_message(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (w != HTMAXBUTTON) return false;
    POINT at = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    ScreenToClient(hwnd, &at);
    mouse_moved(hwnd, at.x, at.y, TME_NONCLIENT);
    if (message == WM_NCLBUTTONDOWN || message == WM_NCLBUTTONDBLCLK)
        button_down(hwnd, MAKELPARAM(at.x, at.y), MOUSE_LEFT, 1);
    if (message == WM_NCLBUTTONUP) button_up(MAKELPARAM(at.x, at.y), MOUSE_LEFT, 0);
    return true;
}

void input_begin_drag(HWND hwnd, WPARAM hit) {
    if (GetKeyState(VK_LBUTTON) >= 0) return; // let go in the meantime
    ReleaseCapture();
    push_event((Event){.kind = EV_MOUSE_UP,
                       .x = input.press_x,
                       .y = input.press_y,
                       .button = MOUSE_LEFT,
                       .mods = mods_now()});
    POINT at;
    GetCursorPos(&at);
    SendMessageW(hwnd, WM_NCLBUTTONDOWN, hit,
                 MAKELPARAM(at.x, at.y)); // returns when the drag is over
}

// ----------------------------------------------------------------

bool input_message(HWND hwnd, UINT message, WPARAM w, LPARAM l, LRESULT *result) {
    *result = 0;
    int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l),
        side = GET_XBUTTON_WPARAM(w) == XBUTTON1 ? MOUSE_BACK : MOUSE_FORWARD;
    switch (message) {
    case WM_KEYDOWN: key_event(EV_KEY_DOWN, w, l); return true;
    case WM_KEYUP: key_event(EV_KEY_UP, w, l); return true;
    case WM_SYSKEYDOWN: // with Alt held, or F10
        key_event(EV_KEY_DOWN, w, l);
        return w != VK_F4; // the system makes Alt+F4 close the window
    case WM_SYSKEYUP: key_event(EV_KEY_UP, w, l); return true;
    case WM_CHAR: typed((wchar_t)w); return true;
    case WM_SYSCHAR: return w != ' '; // Alt+Space opens the window's menu; anything else would beep
    case WM_IME_STARTCOMPOSITION: place_input_method(hwnd); return false;

    case WM_MOUSEMOVE: mouse_moved(hwnd, x, y, 0); return true;
    case WM_NCMOUSEMOVE:
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONUP:
    case WM_NCLBUTTONDBLCLK: return frame_message(hwnd, message, w, l);
    case WM_MOUSELEAVE:
    case WM_NCMOUSELEAVE:
        input.inside = false;
        push_mouse(EV_MOUSE_LEAVE, 0, 0);
        return true;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        button_down(hwnd, l, MOUSE_LEFT, 1 + (message == WM_LBUTTONDBLCLK));
        return true;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK:
        button_down(hwnd, l, MOUSE_MIDDLE, 1 + (message == WM_MBUTTONDBLCLK));
        return true;
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
        button_down(hwnd, l, MOUSE_RIGHT, 1 + (message == WM_RBUTTONDBLCLK));
        return true;
    case WM_XBUTTONDOWN:
    case WM_XBUTTONDBLCLK:
        button_down(hwnd, l, side, 1 + (message == WM_XBUTTONDBLCLK));
        *result = TRUE;
        return true;
    case WM_LBUTTONUP: button_up(l, MOUSE_LEFT, w); return true;
    case WM_MBUTTONUP: button_up(l, MOUSE_MIDDLE, w); return true;
    case WM_RBUTTONUP: button_up(l, MOUSE_RIGHT, w); return true;
    case WM_XBUTTONUP:
        button_up(l, side, w);
        *result = TRUE;
        return true;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: wheel(hwnd, message, w, l); return true;
    default: return false;
    }
}
