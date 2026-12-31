// X11's symbols as text. Keyboards name what they type by such a symbol; most are Unicode with a
// mark on it, the older ones have numbers of their own.
#include "keyboard.h"
#include "base/utf8.h"

enum {
    // Added to a character from Unicode.
    SYMBOL_UNICODE = 0x01000000,
    LAST_CHAR = 0x10FFFF,
    // The number pad.
    SYMBOL_KP_SPACE = 0xFF80,
    SYMBOL_KP_MULTIPLY = 0xFFAA,
    SYMBOL_KP_9 = 0xFFB9,
    SYMBOL_KP_EQUAL = 0xFFBD,
};

// Symbols from before Unicode, in runs of consecutive numbers. A space marks one that isn't used.
static const struct {
    u16 first;
    const char *chars;
} OLD_SYMBOLS[] = {
    {0x01A1,
     "Ą˘Ł ĽŚ  ŠŞŤŹ ŽŻ ą˛ł ľśˇ šşťź˝žżŔ  Ă ĹĆ Č Ę Ě  ĎĐŃŇ  Ő  ŘŮ Ű  Ţ ŕ  ă ĺć č ę ě  ďđńň  ő  řů ű  ţ˙"},
    {0x02A1,
     "Ħ    Ĥ  İ ĞĴ    ħ    ĥ  ı ğĵ        ĊĈ              Ġ  Ĝ    ŬŜ      ċĉ              ġ  ĝ    ŭŝ"},
    {0x03A2,
     "ĸŖ ĨĻ   ĒĢŦ      ŗ ĩļ   ēģŧŊ ŋĀ      Į    Ė  Ī ŅŌĶ     Ų   ŨŪ ā      į    ė  ī ņōķ     ų   ũū"},
    {0x047E,
     "‾                                  。「」、・ヲァィゥェォャュョッーアイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワン゛゜"},
    {0x05AC,
     "،              ؛   ؟ ءآأؤإئابةتثجحخدذرزسشصضطظعغ     ـفقكلمنهوىي\u064B\u064C\u064D\u064E\u064F\u0650\u0651\u0652"},
    {0x06A1,
     "ђѓёєѕіїјљњћќґўџ№ЂЃЁЄЅІЇЈЉЊЋЌҐЎЏюабцдефгхийклмнопярстужвьызшэщчъЮАБЦДЕФГХИЙКЛМНОПЯРСТУЖВЬЫЗШЭЩЧЪ"},
    {0x07A1,
     "ΆΈΉΊΪ ΌΎΫ Ώ  ΅― άέήίϊΐόύϋΰώ     ΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡΣ ΤΥΦΧΨΩ       αβγδεζηθικλμνξοπρσςτυφχψω"},
    {0x08BC, "≤≠≥∫∴∝∞  ∇  ∼≃   ⇔⇒≡      √   ⊂⊃∩∪∧∨               ∂      ƒ    ←↑→↓"},
    {0x0AA1,
     "\u2003\u2002\u2004\u2005\u2007\u2008\u2009\u200A—– ␣ …‥⅓⅔⅕⅖⅗⅘⅙⅚℅  ‒〈.〉    ⅛⅜⅝⅞  ™☓ ◁▷○▯‘’“”℞‰′″ ✝ ▬◀▶●▮◦▫▭△▽☆•▪▲▼☜☞♣♦♥ ✠†‡✓✗♯♭♂♀☎⌕℗‸‚„"},
    {0x0CDF, "‗אבגדהוזחטיךכלםמןנסעףפץצקרשת"},
    {0x0DA1,
     "กขฃคฅฆงจฉชซฌญฎฏฐฑฒณดตถทธนบปผฝพฟภมยรฤลฦวศษสหฬอฮฯะ\u0E31าำ\u0E34\u0E35\u0E36\u0E37\u0E38\u0E39\u0E3A    ฿เแโใไๅๆ"
     "\u0E47\u0E48\u0E49\u0E4A\u0E4B\u0E4C\u0E4D  ๐๑๒๓๔๕๖๗๘๙"},
    {0x0EA1,
     "ㄱㄲㄳㄴㄵㄶㄷㄸㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅃㅄㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ"},
    {0x13BC, "ŒœŸ"},
};

static u32 char_at(const char *text, u32 index) {
    for (u32 c; (c = utf8_next(&text)); index--)
        if (!index) return c == ' ' ? 0 : c;
    return 0;
}

static u32 old_symbol_char(u32 symbol) {
    for (size_t i = 0; i < COUNT(OLD_SYMBOLS); i++) {
        u32 first = OLD_SYMBOLS[i].first;
        // A run never leaves its block of 256.
        if (symbol >= first && symbol >> 8 == first >> 8)
            return char_at(OLD_SYMBOLS[i].chars, symbol - first);
    }
    return 0;
}

u32 symbol_char(u32 symbol) {
    bool latin1 = (symbol >= 0x20 && symbol <= 0x7E) || (symbol >= 0xA0 && symbol <= 0xFF);
    bool currency = symbol >= 0x20A0 && symbol <= 0x20CF;
    if (latin1 || currency) return symbol;
    if (symbol >= SYMBOL_UNICODE + 0xA0 && symbol <= SYMBOL_UNICODE + LAST_CHAR)
        return symbol - SYMBOL_UNICODE;
    if (symbol == SYMBOL_KP_SPACE) return ' ';
    if (symbol == SYMBOL_KP_EQUAL) return '=';
    // * + , - . / 0 to 9, in the order of ASCII.
    if (symbol >= SYMBOL_KP_MULTIPLY && symbol <= SYMBOL_KP_9)
        return symbol - SYMBOL_KP_MULTIPLY + '*';
    return old_symbol_char(symbol);
}

bool symbol_is_keypad(u32 symbol) {
    enum { KP_SPACE = 0xFF80, KP_EQUAL = 0xFFBD };
    return symbol >= KP_SPACE && symbol <= KP_EQUAL;
}

bool symbol_is_modifier(u32 symbol) {
    enum { SHIFT_L = 0xFFE1, HYPER_R = 0xFFEE, MODE_SWITCH = 0xFF7E };
    enum { ISO_LOCK = 0xFE01, ISO_LAST_LOCK = 0xFE1F };
    return (symbol >= SHIFT_L && symbol <= HYPER_R)
           || (symbol >= ISO_LOCK && symbol <= ISO_LAST_LOCK) || symbol == MODE_SWITCH
           || symbol == SYMBOL_NUM_LOCK;
}
