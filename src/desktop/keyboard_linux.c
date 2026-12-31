// Keyboard layouts, symbols and accents. No tables are loaded from disk: the layout comes from the
// display server and the rest is below.
#include "keyboard.h"
#include "base/text.h"
#include "base/utf8.h"
#include <string.h>

enum {
    SYM_MULTI_KEY = 0xFF20,
    SYM_KEYPAD_FIRST = 0xFF80,
    SYM_KEYPAD_LAST = 0xFFBD,
    SYM_UNICODE = 0x01000000
};

// ---- the layout

typedef struct {
    const u8 *at;
    size_t left;
} Input;

static const u8 *take(Input *in, size_t n) {
    if (in->left < n) return NULL;
    const u8 *p = in->at;
    in->at += n;
    in->left -= n;
    return p;
}

static bool read_types(Keymap *map, Input *in, size_t count) {
    KeyType *types = NEW_ARRAY(&map->arena, KeyType, count);
    for (size_t i = 0; i < count; i++) {
        const u8 *head = take(in, 8);
        if (!head) return false;
        u8 entries = head[5], keep = 0;
        const u8 *entry = take(in, (size_t)entries * 8);
        if (!entry || (head[6] && !take(in, (size_t)entries * 4)))
            return false; // the second list says which modifiers stay in force
        KeyLevel *levels = NEW_ARRAY(&map->arena, KeyLevel, entries);
        for (; entries; entries--, entry += 8)
            if (entry[0]) levels[keep++] = (KeyLevel){entry[1], entry[2]};
        types[i] = (KeyType){head[0], keep, levels};
    }
    map->types = types;
    map->type_count = count;
    return true;
}

static bool read_symbols(Keymap *map, Input *in, size_t first_key, size_t keys, size_t total) {
    u32 *symbols = NEW_ARRAY(&map->arena, u32, total);
    size_t used = 0;
    for (size_t k = first_key; k < first_key + keys; k++) {
        const u8 *head = take(in, 8);
        if (!head || k > 255) return false;
        size_t count = (size_t)head[6] | (size_t)head[7] << 8, groups = head[4] & 15;
        const u8 *list = take(in, count * 4);
        if (!list || groups > 4 || groups * head[5] > count || used + count > total) return false;
        KeyInfo info = {.groups = (u8)groups, .width = head[5], .first = (u32)used};
        memcpy(info.type, head, 4);
        if (count) memcpy(symbols + used, list, count * 4);
        map->keys[k] = info;
        used += count;
    }
    map->symbols = symbols;
    map->symbol_count = used;
    return true;
}

static void find_num_lock(Keymap *map, Input *in, size_t entries) {
    for (; entries; entries--) {
        const u8 *entry = take(in, 2);
        if (!entry) return;
        const KeyInfo *key = &map->keys[entry[0]];
        if (key->groups && key->width && map->symbols[key->first] == SYM_NUM_LOCK)
            map->num_lock = entry[1];
    }
}

bool keymap_read(Keymap *map, const u8 *r, size_t len) {
    enum { HEADER = 40 };
    arena_release(&map->arena);
    *map = (Keymap){0};
    if (len < HEADER) return false;
    Input in = {r + HEADER, len - HEADER};
    size_t types = r[15], total_symbols = (size_t)r[18] | (size_t)r[19] << 8;
    if (!read_types(map, &in, types) || !read_symbols(map, &in, r[17], r[20], total_symbols)) {
        memset(map->keys, 0, sizeof map->keys);
        return false;
    }
    find_num_lock(map, &in, r[33]); // we ask for no other part, so it comes right after the symbols
    return true;
}

static int level_of(const KeyType *type, u8 state) {
    u8 wanted = state & type->mods;
    for (int i = 0; i < type->count; i++)
        if (type->at[i].mods == wanted) return type->at[i].level;
    return 0;
}

u32 keymap_symbol(const Keymap *map, u8 keycode, u8 state, int group) {
    const KeyInfo *key = &map->keys[keycode];
    if (!key->groups || !key->width) return 0;
    group %= key->groups;
    size_t type = key->type[group];
    int level = type < map->type_count ? level_of(&map->types[type], state) : 0;
    if (level >= key->width) level = 0;
    return map->symbols[key->first + (u32)(group * key->width + level)];
}

// ---- keys for shortcuts

static const struct {
    u16 symbol, key;
} SPECIAL_KEYS[] = {
    {0xFF08, KEY_BACKSPACE},
    {0xFF09, KEY_TAB},
    {0xFE20, KEY_TAB},
    {0xFF0D, KEY_ENTER},
    {0xFF1B, KEY_ESCAPE},
    {0xFFFF, KEY_DELETE},
    {0xFF63, KEY_INSERT},
    {0xFF50, KEY_HOME},
    {0xFF51, KEY_LEFT},
    {0xFF52, KEY_UP},
    {0xFF53, KEY_RIGHT},
    {0xFF54, KEY_DOWN},
    {0xFF55, KEY_PAGE_UP},
    {0xFF56, KEY_PAGE_DOWN},
    {0xFF57, KEY_END},
    // The number pad with Num Lock off.
    {0xFF8D, KEY_ENTER},
    {0xFF95, KEY_HOME},
    {0xFF96, KEY_LEFT},
    {0xFF97, KEY_UP},
    {0xFF98, KEY_RIGHT},
    {0xFF99, KEY_DOWN},
    {0xFF9A, KEY_PAGE_UP},
    {0xFF9B, KEY_PAGE_DOWN},
    {0xFF9C, KEY_END},
    {0xFF9E, KEY_INSERT},
    {0xFF9F, KEY_DELETE},
};

static int symbol_key(u32 symbol) {
    if (symbol >= 0xFFBE && symbol <= 0xFFC9) return KEY_F1 + (int)(symbol - 0xFFBE);
    for (size_t i = 0; i < COUNT(SPECIAL_KEYS); i++)
        if (SPECIAL_KEYS[i].symbol == symbol) return SPECIAL_KEYS[i].key;
    u32 c = symbol_char(symbol);
    return c >= ' ' && c < 0x7F ? to_upper((int)c) : KEY_NONE;
}
static bool is_keypad(u32 symbol) {
    return symbol >= SYM_KEYPAD_FIRST && symbol <= SYM_KEYPAD_LAST;
}

// What the key says on a US keyboard, for layouts that have no Latin letters. X keycodes are the
// kernel's plus 8.
static int position_key(u8 keycode) {
    static const char us[] = "1234567890-=\0\0QWERTYUIOP[]\0\0ASDFGHJKL;'`\0\\ZXCVBNM,./";
    return keycode >= 10 && keycode - 10u < sizeof us ? us[keycode - 10] : KEY_NONE;
}

int keymap_key(const Keymap *map, u8 keycode, u8 state, int group) {
    u32 now = keymap_symbol(map, keycode, state, group);
    if (is_keypad(now)) return symbol_key(now);
    int position = position_key(keycode);
    if (is_digit(position) && (keymap_symbol(map, keycode, STATE_SHIFT, group) == (u32)position))
        return position; // French digits need Shift
    int groups = map->keys[keycode].groups;
    for (int i = 0; i < groups; i++) { // the layout in use first, then the user's others
        int key = symbol_key(keymap_symbol(map, keycode, 0, group + i));
        if (key) return key;
    }
    return position;
}

u8 keymap_find(const Keymap *map, int key) {
    for (int k = 8; k < 256; k++)
        if (!is_keypad(keymap_symbol(map, (u8)k, 0, 0)) && map->keys[k].groups
            && keymap_key(map, (u8)k, 0, 0) == key)
            return (u8)k;
    return 0;
}

u8 state_mods(u8 state) {
    return (u8)((state & STATE_CTRL ? MOD_CTRL : 0) | (state & STATE_ALT ? MOD_ALT : 0)
                | (state & STATE_SHIFT ? MOD_SHIFT : 0) | (state & STATE_SUPER ? MOD_SUPER : 0));
}

// ---- symbols as text

// Symbols from before Unicode, in runs of consecutive codes. A space marks a code that is not used.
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

u32 symbol_char(u32 symbol) {
    if ((symbol >= 0x20 && symbol <= 0x7E) || (symbol >= 0xA0 && symbol <= 0xFF))
        return symbol; // Latin-1
    if (symbol >= SYM_UNICODE + 0xA0 && symbol <= SYM_UNICODE + 0x10FFFF)
        return symbol - SYM_UNICODE;
    if (symbol >= 0x20A0 && symbol <= 0x20CF) return symbol; // currency signs
    if (symbol == 0xFF80) return ' ';
    if (symbol == 0xFFBD) return '=';
    if (symbol >= 0xFFAA && symbol <= 0xFFB9)
        return symbol - 0xFFAA + '*'; // the number pad: * + , - . / 0 to 9
    for (size_t i = 0; i < COUNT(OLD_SYMBOLS); i++)
        if (symbol >= OLD_SYMBOLS[i].first && symbol >> 8 == OLD_SYMBOLS[i].first >> 8)
            return char_at(OLD_SYMBOLS[i].chars, symbol - OLD_SYMBOLS[i].first);
    return 0;
}

// ---- dead keys and Compose

// `key` stands for the accent after the Compose key. `alone` is what a space after the dead key
// gives, `twice` the dead key again. `plain` and `accented` run in step.
static const struct {
    u16 dead;
    char key;
    const char *alone, *twice, *plain, *accented;
} ACCENTS[] = {
    {0xFE50, '`', "`", "`", "AaEeIiNnOoUuWwYy", "ÀàÈèÌìǸǹÒòÙùẀẁỲỳ"},
    {0xFE51, '\'', "'", "´", "AaCcEeGgIiKkLlMmNnOoPpRrSsUuWwYyZzΑαΕεΗηΙιΟοΥυΩω",
     "ÁáĆćÉéǴǵÍíḰḱĹĺḾḿŃńÓóṔṕŔŕŚśÚúẂẃÝýŹźΆάΈέΉήΊίΌόΎύΏώ"},
    {0xFE52, '^', "^", "^", "AaCcEeGgHhIiJjOoSsUuWwYyZz", "ÂâĈĉÊêĜĝĤĥÎîĴĵÔôŜŝÛûŴŵŶŷẐẑ"},
    {0xFE53, '~', "~", "~", "AaEeIiNnOoUuVvYy", "ÃãẼẽĨĩÑñÕõŨũṼṽỸỹ"},
    {0xFE54, '_', "¯", "¯", "AaEeGgIiOoUuYy", "ĀāĒēḠḡĪīŌōŪūȲȳ"},
    {0xFE55, '(', "˘", "˘", "AaEeGgIiOoUu", "ĂăĔĕĞğĬĭŎŏŬŭ"},
    {0xFE56, '.', "˙", "˙", "AaBbCcDdEeFfGgHhIMmNnOoPpRrSsTtWwXxYyZz",
     "ȦȧḂḃĊċḊḋĖėḞḟĠġḢḣİṀṁṄṅȮȯṖṗṘṙṠṡṪṫẆẇẊẋẎẏŻż"},
    {0xFE57, '"', "\"", "¨", "AaEeHhIiOotUuWwXxYyΙιΥυ", "ÄäËëḦḧÏïÖöẗÜüẄẅẌẍŸÿΪϊΫϋ"},
    {0xFE58, 'o', "˚", "˚", "AaUuwy", "ÅåŮůẘẙ"},
    {0xFE59, '=', "˝", "˝", "OoUu", "ŐőŰű"},
    {0xFE5A, '<', "ˇ", "ˇ", "AaCcDdEeGgHhIijKkLlNnOoRrSsTtUuZz",
     "ǍǎČčĎďĚěǦǧȞȟǏǐǰǨǩĽľŇňǑǒŘřŠšŤťǓǔŽž"},
    {0xFE5B, ',', "¸", "¸", "CcDdEeGgHhKkLlNnRrSsTt", "ÇçḐḑȨȩĢģḨḩĶķĻļŅņŖŗŞşŢţ"},
    {0xFE5C, ';', "˛", "˛", "AaEeIiOoUu", "ĄąĘęĮįǪǫŲų"},
    {0xFE60, '!', ".", ".", "AaBbDdEeHhIiKkLlMmNnOoRrSsTtUuVvWwYyZz",
     "ẠạḄḅḌḍẸẹḤḥỊịḲḳḶḷṂṃṆṇỌọṚṛṢṣṬṭỤụṾṿẈẉỴỵẒẓ"},
    {0xFE61, '?', "?", "?", "AaEeIiOoUuYy", "ẢảẺẻỈỉỎỏỦủỶỷ"},
    {0xFE62, '+', "ʼ", "ʼ", "OoUu", "ƠơƯư"},
    {0xFE63, '/', "/", "/", "BbDdGgHhIiLlOoTtZz", "ɃƀĐđǤǥĦħƗɨŁłØøŦŧƵƶ"},
};
// What else the Compose key makes: pairs, each followed by its result.
static const char *const PAIRS[][2] = {
    {"ss", "ß"}, {"ae", "æ"}, {"AE", "Æ"}, {"oe", "œ"}, {"OE", "Œ"}, {"oo", "°"},
    {"??", "¿"}, {"!!", "¡"}, {"<<", "«"}, {">>", "»"}, {"c=", "€"}, {"e=", "€"},
    {"C=", "€"}, {"L-", "£"}, {"y=", "¥"}, {"c|", "¢"}, {"oc", "©"}, {"or", "®"},
    {"tm", "™"}, {"mu", "µ"}, {"+-", "±"}, {"xx", "×"}, {":-", "÷"}, {"12", "½"},
    {"14", "¼"}, {"34", "¾"}, {"^1", "¹"}, {"^2", "²"}, {"^3", "³"}, {"..", "…"},
    {"th", "þ"}, {"TH", "Þ"}, {"dh", "ð"}, {"DH", "Ð"}, {"so", "§"}, {"p!", "¶"},
};

static void append(char out[32], const char *text) {
    size_t used = strlen(out);
    copy_text(out + used, 32 - used, text);
}
static void append_char(char out[32], u32 c) {
    char text[5] = {0};
    if (c) utf8_put(text, c);
    append(out, text);
}

static int find_dead(u32 symbol) {
    for (int i = 0; i < (int)COUNT(ACCENTS); i++)
        if (ACCENTS[i].dead == symbol) return i;
    return -1;
}
static u32 with_accent(int accent, u32 letter) {
    const char *plain = ACCENTS[accent].plain, *accented = ACCENTS[accent].accented;
    for (u32 c; (c = utf8_next(&plain));) {
        u32 result = utf8_next(&accented);
        if (c == letter) return result;
    }
    return 0;
}

static void finish_dead(int accent, u32 symbol, char out[32]) {
    u32 letter = symbol_char(symbol), result = with_accent(accent, letter);
    if (result) return append_char(out, result);
    if (symbol == ACCENTS[accent].dead) return append(out, ACCENTS[accent].twice);
    if (!letter) return; // Escape or Backspace: never mind
    append(out, ACCENTS[accent].alone);
    if (letter != ' ') append_char(out, letter);
}

static void finish_compose(u32 first, u32 second, char out[32]) {
    for (size_t i = 0; i < COUNT(PAIRS); i++) {
        u32 a = (u32)PAIRS[i][0][0], b = (u32)PAIRS[i][0][1];
        if ((a == first && b == second) || (a == second && b == first))
            return append(out, PAIRS[i][1]);
    }
    for (int i = 0; i < (int)COUNT(ACCENTS); i++) {
        u32 key = (u32)ACCENTS[i].key, letter = key == first ? second : key == second ? first : 0;
        u32 result = letter ? with_accent(i, letter) : 0;
        if (result) return append_char(out, result);
    }
}

bool symbol_is_modifier(u32 symbol) {
    enum { MODE_SWITCH = 0xFF7E };
    return (symbol >= 0xFFE1 && symbol <= 0xFFEE) || (symbol >= 0xFE01 && symbol <= 0xFE1F)
           || symbol == MODE_SWITCH || symbol == SYM_NUM_LOCK;
}

void compose_feed(Compose *c, u32 symbol, char out[32]) {
    out[0] = 0;
    if (symbol_is_modifier(symbol)) return; // Shift for the second letter does not end a sequence
    u32 letter = symbol_char(symbol);
    int dead = c->first ? find_dead(c->first) : -1;
    if (dead >= 0) {
        *c = (Compose){0};
        finish_dead(dead, symbol, out);
    } else if (c->first == SYM_MULTI_KEY && !c->second) {
        c->second = letter;
        if (!letter) *c = (Compose){0};
    } else if (c->first == SYM_MULTI_KEY) {
        u32 before = c->second;
        *c = (Compose){0};
        if (letter) finish_compose(before, letter, out);
    } else if (symbol == SYM_MULTI_KEY || find_dead(symbol) >= 0) {
        c->first = symbol;
    } else {
        append_char(out, letter);
    }
}
