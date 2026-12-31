// Layouts leave a key's type out where it follows from the symbols: letters get one by which Caps
// Lock works like Shift, the keypad one by which Num Lock does.
#include "wayland.h"
#include "base/types.h"

// Small and capital letters lie in Unicode in blocks, or by turns.
typedef enum { NO_CASE, SMALL, CAPITAL, EVEN_CAPITAL, ODD_CAPITAL } LetterCase;

static const struct {
    u16 first, last;
    u8 letter_case;
} LETTERS[] = {
    {'A', 'Z', CAPITAL},          {'a', 'z', SMALL},
    {0xC0, 0xD6, CAPITAL},        {0xD8, 0xDE, CAPITAL},
    {0xDF, 0xF6, SMALL},          {0xF8, 0xFF, SMALL},
    {0x100, 0x12F, EVEN_CAPITAL}, {0x132, 0x137, EVEN_CAPITAL},
    {0x139, 0x148, ODD_CAPITAL},  {0x14A, 0x177, EVEN_CAPITAL},
    {0x178, 0x178, CAPITAL},      {0x179, 0x17E, ODD_CAPITAL},
    {0x17F, 0x17F, SMALL},        {0x18F, 0x18F, CAPITAL},
    {0x1A0, 0x1A5, EVEN_CAPITAL}, {0x1AF, 0x1B0, ODD_CAPITAL},
    {0x1B7, 0x1B7, CAPITAL},      {0x1CD, 0x1DC, ODD_CAPITAL},
    {0x1DE, 0x1EF, EVEN_CAPITAL}, {0x1F8, 0x233, EVEN_CAPITAL},
    {0x259, 0x259, SMALL},        {0x292, 0x292, SMALL},
    {0x386, 0x38F, CAPITAL},      {0x391, 0x3AB, CAPITAL},
    {0x3AC, 0x3AF, SMALL},        {0x3B1, 0x3C1, SMALL},
    {0x3C3, 0x3CE, SMALL},        {0x3D8, 0x3EF, EVEN_CAPITAL},
    {0x400, 0x42F, CAPITAL},      {0x430, 0x45F, SMALL},
    {0x460, 0x4BF, EVEN_CAPITAL}, {0x4C1, 0x4CE, ODD_CAPITAL},
    {0x4D0, 0x52F, EVEN_CAPITAL}, {0x531, 0x556, CAPITAL},
    {0x561, 0x586, SMALL},        {0x1E00, 0x1E95, EVEN_CAPITAL},
    {0x1E9E, 0x1E9E, CAPITAL},    {0x1EA0, 0x1EFF, EVEN_CAPITAL},
};

static LetterCase letter_case(u32 symbol) {
    u32 c = symbol_char(symbol);
    for (size_t i = 0; i < COUNT(LETTERS); i++) {
        if (c < LETTERS[i].first || c > LETTERS[i].last) continue;
        LetterCase found = LETTERS[i].letter_case;
        if (found == EVEN_CAPITAL) return c % 2 == 0 ? CAPITAL : SMALL;
        if (found == ODD_CAPITAL) return c % 2 == 1 ? CAPITAL : SMALL;
        return found;
    }
    return NO_CASE;
}

static bool is_letter_pair(u32 first, u32 second) {
    return letter_case(first) == SMALL && letter_case(second) == CAPITAL;
}

static bool is_keypad(u32 symbol) {
    enum { KP_SPACE = 0xFF80, KP_EQUAL = 0xFFBD };
    return symbol >= KP_SPACE && symbol <= KP_EQUAL;
}

const char *guess_key_type(const u32 symbols[KEYMAP_LEVELS], int levels) {
    bool letters = is_letter_pair(symbols[0], symbols[1]);
    bool keypad = is_keypad(symbols[0]) || is_keypad(symbols[1]);
    if (levels == 1) return "ONE_LEVEL";
    if (levels == 2) {
        if (letters) return "ALPHABETIC";
        return keypad ? "KEYPAD" : "TWO_LEVEL";
    }
    if (levels > 4) return "EIGHT_LEVEL";
    if (letters && is_letter_pair(symbols[2], symbols[3])) return "FOUR_LEVEL_ALPHABETIC";
    if (letters) return "FOUR_LEVEL_SEMIALPHABETIC";
    return keypad ? "FOUR_LEVEL_KEYPAD" : "FOUR_LEVEL";
}
